#include "gb28181/gb_device_session.h"

#include <algorithm>

#include "common/log.h"
#include "common/text_utils.h"
#include "common/time_utils.h"
#include "gb28181/manscdp_xml.h"

static const char *const kTag = "GbDevice";
static const char *const kUserAgent = "n9_gb28181";
static constexpr int kUnregisterWaitMs = 3000;

const char *getRegisterStateName(RegisterState state) {
    switch (state) {
    case RegisterState::Unregistered:
        return "未注册";
    case RegisterState::WaitingChallenge:
        return "等 401";
    case RegisterState::WaitingAuthorizedReply:
        return "等 200";
    case RegisterState::Registered:
        return "已注册";
    }
    return "?";
}

GbDeviceSession::GbDeviceSession(const GbDeviceConfig &requestedConfig) : config(requestedConfig) {}

bool GbDeviceSession::start() {
    if (!transport.bindLocalPort(config.localSipPort)) {
        return false;
    }
    localIp = config.localIp.empty() ? findLocalIpTowards(config.platformIp, config.platformPort) : config.localIp;
    if (localIp.empty()) {
        LOGE(kTag, "找不到去 %s 的本机 IP：网线插了吗？", config.platformIp.c_str());
        return false;
    }
    LOGI(kTag, "设备 %s，本机 %s:%d → 平台 %s（%s:%d，域 %s）", config.deviceId.c_str(), localIp.c_str(),
         transport.getLocalPort(), config.platformId.c_str(), config.platformIp.c_str(), config.platformPort,
         config.platformDomain.c_str());
    startNewRegistration("启动");
    return true;
}

void GbDeviceSession::runOnce(int receiveTimeoutMs) {
    std::string receivedText;
    std::string senderIp;
    int senderPort = 0;
    if (transport.receive(receiveTimeoutMs, receivedText, senderIp, senderPort)) {
        handleReceivedText(receivedText, senderIp, senderPort);
    }
    checkTimers();
}

void GbDeviceSession::stop() {
    stopPushAndClearDialog("程序退出");
    if (registrationExpireAtUs > 0 && !hasAuthFailed) {
        isUnregistering = true;
        hasUnregisterFinished = false;
        registrationExpireAtUs = 0; // 注销期间不再发心跳
        LOGI(kTag, "注销（Expires: 0）");
        sendRegister(false, 0);
        const int64_t deadlineUs = getSteadyTimeUs() + kUnregisterWaitMs * 1000LL;
        while (!hasUnregisterFinished && getSteadyTimeUs() < deadlineUs) {
            runOnce(100);
        }
        if (!hasUnregisterFinished) {
            LOGW(kTag, "注销 %d ms 内没等到 200，直接退出", kUnregisterWaitMs);
        }
    }
    registerState = RegisterState::Unregistered;
    transport.closeSocket();
}

void GbDeviceSession::startNewRegistration(const char *reason) {
    LOGI(kTag, "开始注册（%s）", reason);
    registerState = RegisterState::Unregistered;
    registrationExpireAtUs = 0;
    pendingKeepaliveCallId.clear();
    keepaliveMissCount = 0;
    nextRegisterAttemptUs = 0;
    registerCallId = makeCallId();
    registerFromTag = makeRandomHexText(10);
    registerCSeq = 0;
    sendRegister(false, config.registerExpiresSeconds);
}

void GbDeviceSession::scheduleRegisterRetry(const char *reason) {
    LOGW(kTag, "%s，%d 秒后重新注册", reason, config.registerRetryIntervalSeconds);
    registerState = RegisterState::Unregistered;
    registrationExpireAtUs = 0;
    nextRegisterAttemptUs = getSteadyTimeUs() + config.registerRetryIntervalSeconds * 1000000LL;
}

void GbDeviceSession::sendRegister(bool shouldAttachAuthorization, int expiresSeconds) {
    ++registerCSeq;
    registerExpiresSecondsInFlight = expiresSeconds;
    // GB28181：REGISTER 的 From、To 都是设备自己
    SipMessage request = buildRequestToPlatform("REGISTER", registerCallId, registerFromTag, registerCSeq);
    request.setHeader("To", "<sip:" + config.deviceId + "@" + config.platformDomain + ">");
    request.addHeader("Contact", buildContactValue());
    if (shouldAttachAuthorization) {
        // Digest 的 uri 必须和 REGISTER 的 Request-URI 一字不差（平台用它重算 response）
        const std::string digestUri = request.requestUri;
        const std::string clientNonce = makeRandomHexText(16);
        const std::string nonceCount = "00000001"; // 每个 nonce 只用一次，所以总是 1
        const std::string digestResponse = computeDigestResponse(lastChallenge, "REGISTER", digestUri, config.deviceId,
                                                                 config.password, clientNonce, nonceCount);
        LOGI(kTag, "Digest：realm=%s nonce=%s qop=%s → response=%s", lastChallenge.realm.c_str(),
             lastChallenge.nonce.c_str(), lastChallenge.qop.empty() ? "（无）" : lastChallenge.qop.c_str(),
             digestResponse.c_str());
        request.addHeader(isProxyChallenge ? "Proxy-Authorization" : "Authorization",
                          buildAuthorizationHeader(lastChallenge, digestUri, config.deviceId, digestResponse,
                                                   clientNonce, nonceCount));
    }
    request.addHeader("Expires", std::to_string(expiresSeconds));
    request.addHeader("User-Agent", kUserAgent);
    registerState = shouldAttachAuthorization ? RegisterState::WaitingAuthorizedReply : RegisterState::WaitingChallenge;
    registerRequestSentUs = getSteadyTimeUs();
    LOGI(kTag, "→ REGISTER（CSeq %d，Expires %d，%s）", registerCSeq, expiresSeconds,
         shouldAttachAuthorization ? "带鉴权" : "不带鉴权");
    sendToPlatform(request);
}

void GbDeviceSession::sendKeepalive() {
    pendingKeepaliveCallId = makeCallId();
    SipMessage request = buildRequestToPlatform("MESSAGE", pendingKeepaliveCallId, makeRandomHexText(10), ++messageCSeq);
    request.addHeader("Content-Type", kManscdpContentType);
    request.addHeader("User-Agent", kUserAgent);
    request.body = buildKeepaliveXml(config, ++keepaliveSn);
    LOGD(kTag, "→ 心跳 MESSAGE（SN %d）", keepaliveSn);
    sendToPlatform(request);
}

void GbDeviceSession::checkTimers() {
    if (hasAuthFailed || isUnregistering) {
        return;
    }
    const int64_t nowUs = getSteadyTimeUs();
    if (hasDialog && !dialog.isAcked) {
        if (nowUs - dialog.answeredAtUs >= config.ackTimeoutMs * 1000LL) {
            stopPushAndClearDialog("回了 200 一直没等到 ACK");
        } else if (nowUs >= dialog.nextOkResendAtUs) {
            LOGD(kTag, "还没收到 ACK，重发 200（间隔 %d ms）", dialog.okResendIntervalMs);
            transport.sendTo(dialog.remoteIp, dialog.remotePort, dialog.okResponseText);
            dialog.okResendIntervalMs = std::min(dialog.okResendIntervalMs * 2, 4000);
            dialog.nextOkResendAtUs = nowUs + dialog.okResendIntervalMs * 1000LL;
        }
    }
    if (pushSessionPtr && !pushSessionPtr->isRunning()) {
        stopPushAndClearDialog("推流线程自己停了");
    }
    const bool isWaitingRegisterReply = registerState == RegisterState::WaitingChallenge ||
                                        registerState == RegisterState::WaitingAuthorizedReply;
    if (isWaitingRegisterReply && nowUs - registerRequestSentUs > config.transactionTimeoutMs * 1000LL) {
        scheduleRegisterRetry("REGISTER 没回");
        return;
    }
    if (registerState == RegisterState::Unregistered && nextRegisterAttemptUs > 0 && nowUs >= nextRegisterAttemptUs) {
        startNewRegistration("重试");
        return;
    }
    if (registrationExpireAtUs > 0 && nowUs >= registrationExpireAtUs) {
        startNewRegistration("注册过期");
        return;
    }
    if (registerState == RegisterState::Registered && nowUs >= registrationRefreshAtUs) {
        LOGI(kTag, "到了 Expires 的 2/3，续约");
        sendRegister(false, config.registerExpiresSeconds);
    }
    if (registrationExpireAtUs > 0 && nowUs >= nextKeepaliveUs) {
        if (!pendingKeepaliveCallId.empty()) {
            ++keepaliveMissCount;
            LOGW(kTag, "上一条心跳没回（连续 %d 次）", keepaliveMissCount);
            if (keepaliveMissCount >= config.maxKeepaliveMissCount) {
                startNewRegistration("心跳连续没回，平台可能重启了");
                return;
            }
        }
        sendKeepalive();
        nextKeepaliveUs = nowUs + config.keepaliveIntervalSeconds * 1000000LL;
    }
}

void GbDeviceSession::handleReceivedText(const std::string &text, const std::string &senderIp, int senderPort) {
    logSipText("←", text);
    SipMessage message;
    if (!parseSipMessage(text, message)) {
        LOGW(kTag, "收到 %s:%d 的 %zu 字节，解析不了，丢掉", senderIp.c_str(), senderPort, text.size());
        return;
    }
    if (message.isRequest) {
        handleRequest(message, senderIp, senderPort);
    } else {
        handleResponse(message);
    }
}

void GbDeviceSession::handleResponse(const SipMessage &response) {
    const std::string cseqMethod = response.getCSeqMethod();
    if (cseqMethod == "REGISTER") {
        handleRegisterResponse(response);
    } else if (cseqMethod == "MESSAGE") {
        handleMessageResponse(response);
    } else {
        LOGD(kTag, "← %d %s（%s），不处理", response.statusCode, response.reasonPhrase.c_str(), cseqMethod.c_str());
    }
}

void GbDeviceSession::handleRegisterResponse(const SipMessage &response) {
    if (response.getCallId() != registerCallId || response.getCSeqNumber() != registerCSeq) {
        LOGD(kTag, "← 旧的 REGISTER 回复（CSeq %d），忽略", response.getCSeqNumber());
        return;
    }
    LOGI(kTag, "← %d %s（REGISTER）", response.statusCode, response.reasonPhrase.c_str());
    if (response.statusCode < 200) {
        return;
    }
    if (response.statusCode == 401 || response.statusCode == 407) {
        if (registerState != RegisterState::WaitingChallenge) {
            // 带了鉴权还是 401：密码错，或者 nonce 过期。不刷屏，停下来等人看
            hasAuthFailed = true;
            registerState = RegisterState::Unregistered;
            LOGE(kTag, "鉴权失败：带 Authorization 还是 %d。检查密码、设备 ID 是否在平台登记；不再重试",
                 response.statusCode);
            return;
        }
        isProxyChallenge = response.statusCode == 407;
        const std::string headerName = isProxyChallenge ? "Proxy-Authenticate" : "WWW-Authenticate";
        if (!parseDigestChallenge(response.getHeader(headerName), lastChallenge)) {
            hasAuthFailed = true;
            registerState = RegisterState::Unregistered;
            LOGE(kTag, "%s 解析不了：%s", headerName.c_str(), response.getHeader(headerName).c_str());
            return;
        }
        sendRegister(true, registerExpiresSecondsInFlight);
        return;
    }
    if (response.statusCode == 403) {
        hasAuthFailed = true;
        registerState = RegisterState::Unregistered;
        LOGE(kTag, "鉴权失败：403 Forbidden，不再重试");
        return;
    }
    if (response.statusCode != 200) {
        if (isUnregistering) {
            hasUnregisterFinished = true;
            return;
        }
        scheduleRegisterRetry("REGISTER 被拒");
        return;
    }

    if (registerExpiresSecondsInFlight == 0) {
        hasUnregisterFinished = true;
        registerState = RegisterState::Unregistered;
        LOGI(kTag, "已注销");
        return;
    }
    // 平台可以改 Expires（回复里的 Expires 头优先），没有就按我们请求的
    int grantedExpiresSeconds = registerExpiresSecondsInFlight;
    int headerExpiresSeconds = 0;
    if (parseIntText(response.getHeader("Expires"), headerExpiresSeconds) && headerExpiresSeconds > 0) {
        grantedExpiresSeconds = headerExpiresSeconds;
    }
    const int64_t nowUs = getSteadyTimeUs();
    const bool wasOnline = registrationExpireAtUs > 0;
    registerState = RegisterState::Registered;
    registrationExpireAtUs = nowUs + grantedExpiresSeconds * 1000000LL;
    registrationRefreshAtUs = nowUs + grantedExpiresSeconds * 1000000LL * 2 / 3;
    if (wasOnline) {
        LOGI(kTag, "续约成功，有效期 %d 秒", grantedExpiresSeconds);
        return;
    }
    ++registerSuccessCount;
    keepaliveMissCount = 0;
    pendingKeepaliveCallId.clear();
    nextKeepaliveUs = nowUs; // 注册上马上发第一条心跳，平台好尽快标"在线"
    LOGI(kTag, "注册成功（第 %d 次），有效期 %d 秒，心跳 %d 秒一次", registerSuccessCount, grantedExpiresSeconds,
         config.keepaliveIntervalSeconds);
}

void GbDeviceSession::handleMessageResponse(const SipMessage &response) {
    if (response.getCallId() != pendingKeepaliveCallId || pendingKeepaliveCallId.empty()) {
        LOGD(kTag, "← %d（MESSAGE，不是心跳）", response.statusCode);
        return;
    }
    if (response.statusCode < 200) {
        return;
    }
    pendingKeepaliveCallId.clear();
    if (response.statusCode == 200) {
        keepaliveMissCount = 0;
        ++keepaliveOkCount;
        LOGI(kTag, "心跳 200（第 %d 次）", keepaliveOkCount);
        return;
    }
    // 平台重启后不认识这台设备，心跳会回 4xx（WVP 具体回几推断，抓包看）
    LOGW(kTag, "心跳被拒：%d %s", response.statusCode, response.reasonPhrase.c_str());
    startNewRegistration("心跳被拒");
}

void GbDeviceSession::handleRequest(const SipMessage &request, const std::string &senderIp, int senderPort) {
    LOGI(kTag, "← %s（来自 %s:%d）", request.method.c_str(), senderIp.c_str(), senderPort);
    if (request.method == "MESSAGE") {
        handleMessageRequest(request, senderIp, senderPort);
        return;
    }
    if (request.method == "OPTIONS") {
        sendToAddress(buildSipResponse(request, 200, "OK"), senderIp, senderPort);
        return;
    }
    if (request.method == "INVITE") {
        handleInvite(request, senderIp, senderPort);
        return;
    }
    if (request.method == "ACK") {
        handleAck(request); // ACK 不回
        return;
    }
    if (request.method == "BYE") {
        handleBye(request, senderIp, senderPort);
        return;
    }
    LOGW(kTag, "%s 不处理，回 501", request.method.c_str());
    sendToAddress(buildSipResponse(request, 501, "Not Implemented"), senderIp, senderPort);
}

void GbDeviceSession::handleMessageRequest(const SipMessage &request, const std::string &senderIp, int senderPort) {
    // 先回 200 表示"收到了"；查询的结果另起一条 MESSAGE 发回去
    sendToAddress(buildSipResponse(request, 200, "OK"), senderIp, senderPort);
    const std::string cmdType = getXmlElementText(request.body, "CmdType");
    const std::string querySn = getXmlElementText(request.body, "SN");
    LOGI(kTag, "平台查询：CmdType=%s SN=%s", cmdType.c_str(), querySn.c_str());
    if (cmdType == "Catalog") {
        sendQueryResponse(buildCatalogResponseXml(config, querySn));
    } else if (cmdType == "DeviceInfo") {
        sendQueryResponse(buildDeviceInfoResponseXml(config, querySn));
    } else {
        LOGW(kTag, "CmdType=%s 本阶段不回结果", cmdType.c_str());
    }
}

void GbDeviceSession::sendQueryResponse(const std::string &responseXml) {
    SipMessage request = buildRequestToPlatform("MESSAGE", makeCallId(), makeRandomHexText(10), ++messageCSeq);
    request.addHeader("Content-Type", kManscdpContentType);
    request.addHeader("User-Agent", kUserAgent);
    request.body = responseXml;
    LOGI(kTag, "→ MESSAGE（%s 响应）", getXmlElementText(responseXml, "CmdType").c_str());
    sendToPlatform(request);
}

void GbDeviceSession::handleInvite(const SipMessage &request, const std::string &senderIp, int senderPort) {
    const std::string callId = request.getCallId();
    if (hasDialog && callId == dialog.callId) {
        // 平台没收到我们的 200（UDP 丢了）会重发同一个 INVITE：重发上次的 200，不另起推流
        LOGI(kTag, "重复的 INVITE（同一个 Call-ID），重发上次的 200");
        transport.sendTo(senderIp, senderPort, dialog.okResponseText);
        return;
    }
    if (hasDialog) {
        LOGW(kTag, "已经在推一路了，回 486（本阶段同时只推 1 路）");
        sendToAddress(buildSipResponse(request, 486, "Busy Here"), senderIp, senderPort);
        return;
    }
    // 100 Trying：告诉平台"收到了，在处理"，平台就不会再重发 INVITE
    sendToAddress(buildSipResponse(request, 100, "Trying"), senderIp, senderPort);

    SdpOffer offer;
    if (!parseSdpOffer(request.body, offer)) {
        LOGE(kTag, "INVITE 里的 SDP 解析不了，回 400");
        sendToAddress(buildSipResponse(request, 400, "Bad Request"), senderIp, senderPort);
        return;
    }
    LOGI(kTag, "点播：s=%s，推到 %s:%d，SSRC=%s，%s", offer.sessionName.c_str(), offer.mediaReceiverIp.c_str(),
         offer.mediaReceiverPort, offer.ssrcDecimal.c_str(), offer.isTcpRequested ? "TCP" : "UDP");
    if (offer.isTcpRequested) {
        LOGW(kTag, "平台要 TCP 推流，本阶段只支持 UDP，回 488。到平台点播设置里改成 UDP");
        sendToAddress(buildSipResponse(request, 488, "Not Acceptable Here"), senderIp, senderPort);
        return;
    }

    SipMessage response = buildSipResponse(request, 200, "OK");
    response.setHeader("To", request.getHeader("To") + ";tag=" + makeRandomHexText(10)); // 建立对话，To 必须带 tag
    response.addHeader("Contact", buildContactValue());
    response.addHeader("Content-Type", "APPLICATION/SDP");
    response.addHeader("User-Agent", kUserAgent);
    response.body = buildSdpAnswer(config, localIp, config.localRtpPort, offer.ssrcDecimal);

    hasDialog = true;
    dialog = InviteDialog();
    dialog.callId = callId;
    dialog.offer = offer;
    dialog.okResponseText = serializeSipMessage(response);
    dialog.remoteIp = senderIp;
    dialog.remotePort = senderPort;
    dialog.answeredAtUs = getSteadyTimeUs();
    dialog.nextOkResendAtUs = dialog.answeredAtUs + dialog.okResendIntervalMs * 1000LL;
    LOGI(kTag, "→ 200 OK（INVITE），等 ACK 再推流");
    logSipText("→", dialog.okResponseText);
    transport.sendTo(senderIp, senderPort, dialog.okResponseText);
}

void GbDeviceSession::handleAck(const SipMessage &request) {
    if (!hasDialog || request.getCallId() != dialog.callId) {
        LOGD(kTag, "不认识的 ACK，忽略");
        return;
    }
    if (dialog.isAcked) {
        return; // 我们重发的 200 换来的重复 ACK
    }
    dialog.isAcked = true;
    startPush();
}

void GbDeviceSession::handleBye(const SipMessage &request, const std::string &senderIp, int senderPort) {
    if (!hasDialog || request.getCallId() != dialog.callId) {
        LOGW(kTag, "不认识的 BYE，回 481");
        sendToAddress(buildSipResponse(request, 481, "Call/Transaction Does Not Exist"), senderIp, senderPort);
        return;
    }
    sendToAddress(buildSipResponse(request, 200, "OK"), senderIp, senderPort);
    stopPushAndClearDialog("平台 BYE");
}

void GbDeviceSession::startPush() {
    uint32_t ssrc = 0;
    if (!parseSsrcDecimal(dialog.offer.ssrcDecimal, ssrc)) {
        LOGW(kTag, "SDP 里没有可用的 y=（%s），SSRC 用 0", dialog.offer.ssrcDecimal.c_str());
    }
    std::unique_ptr<AccessUnitSource> sourcePtr = sourceFactory ? sourceFactory() : nullptr;
    if (!sourcePtr) {
        LOGE(kTag, "拿不到码流源，不推流");
        return;
    }
    MediaPushTarget target;
    target.receiverIp = dialog.offer.mediaReceiverIp;
    target.receiverPort = dialog.offer.mediaReceiverPort;
    target.ssrc = ssrc;
    target.localRtpPort = config.localRtpPort;
    target.fps = config.pushFps;
    target.dropEveryNthPacket = config.dropEveryNthRtpPacket;
    pushSessionPtr = std::make_unique<MediaPushSession>(std::move(sourcePtr), target);
    if (!pushSessionPtr->start()) {
        LOGE(kTag, "推流线程起不来");
        pushSessionPtr.reset();
        return;
    }
    ++pushStartCount;
    LOGI(kTag, "收到 ACK，开始推流（第 %d 次）", pushStartCount);
}

void GbDeviceSession::stopPushAndClearDialog(const char *reason) {
    if (!hasDialog && !pushSessionPtr) {
        return;
    }
    LOGI(kTag, "结束点播：%s", reason);
    if (pushSessionPtr) {
        pushSessionPtr->stop();
        pushSessionPtr.reset();
    }
    hasDialog = false;
    dialog = InviteDialog();
}

SipMessage GbDeviceSession::buildRequestToPlatform(const std::string &method, const std::string &callId,
                                                   const std::string &fromTag, int cseqNumber) const {
    SipMessage request;
    request.isRequest = true;
    request.method = method;
    request.requestUri = getPlatformUri();
    request.addHeader("Via", buildViaValue());
    request.addHeader("From", "<sip:" + config.deviceId + "@" + config.platformDomain + ">;tag=" + fromTag);
    request.addHeader("To", "<sip:" + config.platformId + "@" + config.platformDomain + ">");
    request.addHeader("Call-ID", callId);
    request.addHeader("CSeq", std::to_string(cseqNumber) + " " + method);
    request.addHeader("Max-Forwards", "70");
    return request;
}

std::string GbDeviceSession::buildViaValue() const {
    // branch 以 z9hG4bK 开头 = 按 RFC 3261 生成（17.2.3）；rport 让平台按实际来源端口回（RFC 3581），过 NAT 用
    return "SIP/2.0/UDP " + localIp + ":" + std::to_string(transport.getLocalPort()) + ";rport;branch=z9hG4bK" +
           makeRandomHexText(12);
}

std::string GbDeviceSession::buildContactValue() const {
    return "<sip:" + config.deviceId + "@" + localIp + ":" + std::to_string(transport.getLocalPort()) + ">";
}

std::string GbDeviceSession::getPlatformUri() const { return "sip:" + config.platformId + "@" + config.platformDomain; }

std::string GbDeviceSession::makeCallId() const { return makeRandomHexText(24) + "@" + localIp; }

void GbDeviceSession::sendToPlatform(const SipMessage &message) {
    sendToAddress(message, config.platformIp, config.platformPort);
}

void GbDeviceSession::sendToAddress(const SipMessage &message, const std::string &remoteIp, int remotePort) {
    const std::string text = serializeSipMessage(message);
    logSipText("→", text);
    transport.sendTo(remoteIp, remotePort, text);
}

void GbDeviceSession::logSipText(const char *direction, const std::string &text) const {
    if (config.shouldLogSipText) {
        LOGV(kTag, "%s\n%s", direction, text.c_str());
    }
}
