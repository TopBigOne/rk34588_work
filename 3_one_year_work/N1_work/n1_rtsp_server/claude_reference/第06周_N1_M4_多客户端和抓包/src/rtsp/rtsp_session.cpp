#include "rtsp/rtsp_session.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sys/socket.h>
#include <unistd.h>

#include "app/app_config.h"
#include "common/log.h"
#include "common/socket_utils.h"
#include "rtsp/rtsp_response.h"
#include "rtsp/sdp_builder.h"

static const char *const kTag = "RtspSession";

// 回复 OPTIONS 时列出的方法。不列 GET_PARAMETER，ffplay 的保活就会发 OPTIONS（FFmpeg rtspdec.c）
static const char *const kPublicMethods = "OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN";

/**
 * @brief 生成 8 位十六进制的随机 Session ID
 * @return 例如 "1A2B3C4D"
 */
static std::string makeRandomSessionId() {
    std::random_device randomDevice;
    char sessionIdText[9];
    snprintf(sessionIdText, sizeof(sessionIdText), "%08X", static_cast<unsigned>(randomDevice()));
    return sessionIdText;
}

RtspSession::RtspSession(int requestedSocketFd, const StreamDescription &requestedStream,
                         AccessUnitSource *requestedSource, const FaultInjectionConfig &requestedFaultInjection)
    : socketFd(requestedSocketFd), stream(requestedStream), source(requestedSource),
      faultInjection(requestedFaultInjection) {}

RtspSession::~RtspSession() {
    // 先停发送线程（它还在用 socketFd），再关 socket
    stopStreamSender();
    if (socketFd >= 0) {
        close(socketFd);
    }
}

void RtspSession::runRequestLoop() {
    char recvBuffer[4096];
    while (state != SessionState::Closed) {
        // 第 1 步 先把缓冲区里已有的完整请求（或 '$' 帧）都处理掉
        bool isWaitingForMoreData = false;
        while (!receivedText.empty() && !isWaitingForMoreData) {
            bool isFrameIncomplete = false;
            if (discardInterleavedFrame(isFrameIncomplete)) {
                isWaitingForMoreData = isFrameIncomplete;
                continue;
            }
            RtspRequest request;
            size_t consumedBytes = 0;
            const RequestParseResult parseResult = parseRtspRequest(receivedText, request, consumedBytes);
            if (parseResult == RequestParseResult::NeedMoreData) {
                isWaitingForMoreData = true;
            } else if (parseResult == RequestParseResult::Malformed) {
                LOGW(kTag, "收到格式不对的请求，回 400 并断开：%.80s", receivedText.c_str());
                const std::string responseText = buildRtspResponse(400, "Bad Request", -1, {}, "");
                sendBytesLocked(reinterpret_cast<const uint8_t *>(responseText.data()), responseText.size());
                return;
            } else {
                receivedText.erase(0, consumedBytes);
                if (!handleRequest(request)) {
                    return;
                }
            }
        }

        // 第 2 步 收更多字节。返回值：>0 收到的字节数；0 = 对方正常关闭了连接；-1 = 出错
        const ssize_t receivedBytes = recv(socketFd, recvBuffer, sizeof(recvBuffer), 0);
        if (receivedBytes == 0) {
            LOGI(kTag, "recv 返回 0：连接已关闭（客户端关了，或者源读完后服务端 shutdown 了）");
            return;
        }
        if (receivedBytes < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOGW(kTag, "recv 失败：%s", strerror(errno));
            return;
        }
        receivedText.append(recvBuffer, static_cast<size_t>(receivedBytes));
    }
}

bool RtspSession::discardInterleavedFrame(bool &isFrameIncomplete) {
    isFrameIncomplete = false;
    if (receivedText[0] != '$') {
        return false;
    }
    if (receivedText.size() < 4) {
        isFrameIncomplete = true;
        return true;
    }
    const uint8_t channel = static_cast<uint8_t>(receivedText[1]);
    const size_t frameSizeBytes = (static_cast<uint8_t>(receivedText[2]) << 8) | static_cast<uint8_t>(receivedText[3]);
    if (receivedText.size() < 4 + frameSizeBytes) {
        isFrameIncomplete = true;
        return true;
    }
    LOGD(kTag, "丢掉客户端发来的 interleaved 帧：通道 %u，%zu 字节", channel, frameSizeBytes);
    receivedText.erase(0, 4 + frameSizeBytes);
    return true;
}

bool RtspSession::handleRequest(const RtspRequest &request) {
    LOGI(kTag, "收到 %s %s（CSeq %d，状态 %d）", request.methodText.c_str(), request.url.c_str(), request.cseq,
         static_cast<int>(state));
    for (const auto &[headerName, headerValue] : request.headers) {
        LOGD(kTag, "    %s: %s", headerName.c_str(), headerValue.c_str());
    }
    // 没有 CSeq 的请求没法回（客户端对不上），RFC 2326 第 12.17 节规定每个请求都要带
    if (request.cseq < 0) {
        return sendResponse(400, "Bad Request", request, {});
    }
    switch (request.method) {
    case RtspMethod::Options:
        return handleOptions(request);
    case RtspMethod::Describe:
        return handleDescribe(request);
    case RtspMethod::Setup:
        return handleSetup(request);
    case RtspMethod::Play:
        return handlePlay(request);
    case RtspMethod::Teardown:
        return handleTeardown(request);
    case RtspMethod::Unknown:
        break;
    }
    return sendResponse(501, "Not Implemented", request, {});
}

bool RtspSession::handleOptions(const RtspRequest &request) {
    return sendResponse(200, "OK", request, {{"Public", kPublicMethods}});
}

bool RtspSession::handleDescribe(const RtspRequest &request) {
    std::string urlPath = getUrlPath(request.url);
    if (!urlPath.empty() && urlPath.back() == '/') {
        urlPath.pop_back();
    }
    if (urlPath != stream.streamName) {
        LOGW(kTag, "没有这个流：%s（只有 %s）", urlPath.c_str(), stream.streamName.c_str());
        return sendResponse(404, "Not Found", request, {});
    }
    ParameterSets sdpParameterSets = stream.parameterSets;
    if (faultInjection.shouldCorruptSdpSps) {
        // 故障注入：改掉 SPS 中间一个字节（宽高、参考帧数等字段都在这一段），客户端按错误的 SPS 初始化解码器
        sdpParameterSets.sps[sdpParameterSets.sps.size() / 2] ^= 0xFF;
    }
    const std::string sdpText = buildSdp(stream.codec, sdpParameterSets, kPayloadType);
    if (sdpText.empty()) {
        return sendResponse(500, "Internal Server Error", request, {});
    }
    // Content-Base：后面 SETUP 的 URL 以它为基准拼 a=control（track0）。用请求里的 URL，不写板子 IP
    std::string contentBase = request.url;
    if (contentBase.back() != '/') {
        contentBase += '/';
    }
    return sendResponse(200, "OK", request, {{"Content-Base", contentBase}, {"Content-Type", "application/sdp"}},
                        sdpText);
}

bool RtspSession::handleSetup(const RtspRequest &request) {
    if (state != SessionState::Init && state != SessionState::Ready) {
        return sendResponse(455, "Method Not Valid in This State", request, {});
    }
    // SETUP 的 URL 应该是 Content-Base + track0
    const std::string expectedPath = stream.streamName + "/track0";
    if (getUrlPath(request.url) != expectedPath) {
        LOGW(kTag, "SETUP 的 URL 不对：%s（应该以 %s 结尾）", request.url.c_str(), expectedPath.c_str());
        return sendResponse(404, "Not Found", request, {});
    }
    // 已经有 Session 时，客户端再 SETUP 必须带上同一个 Session
    if (!sessionId.empty() && !hasMatchingSessionId(request)) {
        return sendResponse(454, "Session Not Found", request, {});
    }

    // Transport 只接受 RTP over TCP（interleaved）：adb 只转发 TCP，UDP 包过不来
    const std::string transport = request.findHeader("transport");
    const size_t interleavedIndex = transport.find("interleaved=");
    if (transport.find("RTP/AVP/TCP") == std::string::npos || interleavedIndex == std::string::npos) {
        LOGW(kTag, "客户端要的传输方式不支持：%s（只支持 RTP/AVP/TCP;interleaved）", transport.c_str());
        return sendResponse(461, "Unsupported Transport", request, {});
    }
    // interleaved=0-1：RTP 走通道 0，RTCP 走通道 1。原样回给客户端
    size_t channelsEndIndex = transport.find(';', interleavedIndex);
    if (channelsEndIndex == std::string::npos) {
        channelsEndIndex = transport.size();
    }
    const std::string interleavedChannels =
        transport.substr(interleavedIndex + 12, channelsEndIndex - interleavedIndex - 12);
    transportReply = "RTP/AVP/TCP;unicast;interleaved=" + interleavedChannels;
    rtpChannel = static_cast<uint8_t>(std::atoi(interleavedChannels.c_str())); // "0-1" → 0

    if (sessionId.empty()) {
        sessionId = makeRandomSessionId();
    }
    state = SessionState::Ready;
    return sendResponse(200, "OK", request,
                        {{"Transport", transportReply},
                         {"Session", sessionId + ";timeout=" + std::to_string(kSessionTimeoutSeconds)}});
}

bool RtspSession::handlePlay(const RtspRequest &request) {
    if (state != SessionState::Ready && state != SessionState::Playing) {
        return sendResponse(455, "Method Not Valid in This State", request, {});
    }
    if (!hasMatchingSessionId(request)) {
        return sendResponse(454, "Session Not Found", request, {});
    }
    if (state == SessionState::Playing) {
        // 已经在发了（N1 不支持暂停 / 拖动），只回复
        return sendResponse(200, "OK", request, {{"Session", sessionId}, {"Range", "npt=0.000-"}});
    }
    // RTP-Info（RFC 2326 第 12.33 节）：告诉客户端第一个 RTP 包的 seq 和时间戳对应 Range 的起点
    streamSenderPtr = std::make_unique<StreamSender>(stream.codec, faultInjection);
    const std::string rtpInfo = "url=" + request.url + ";seq=" +
                                std::to_string(streamSenderPtr->getInitialSequenceNumber()) +
                                ";rtptime=" + std::to_string(streamSenderPtr->getInitialRtpTimestamp());
    // 先回复再开始发 RTP：客户端要先收到 PLAY 的 200，才会去解析后面的 '$' 帧
    if (!sendResponse(200, "OK", request,
                      {{"Session", sessionId}, {"Range", "npt=0.000-"}, {"RTP-Info", rtpInfo}})) {
        return false;
    }
    state = SessionState::Playing;
    if (source == nullptr) {
        LOGI(kTag, "进入 Playing。没有帧可发（m1 只走信令），客户端会停在等数据");
        return true;
    }
    streamSenderPtr->start(
        *source, rtpChannel,
        [this](const uint8_t *data, size_t sizeBytes) { return sendBytesLocked(data, sizeBytes); },
        [this]() { closeConnectionAfterStreamEnd(); });
    return true;
}

bool RtspSession::handleTeardown(const RtspRequest &request) {
    if (!hasMatchingSessionId(request)) {
        return sendResponse(454, "Session Not Found", request, {});
    }
    stopStreamSender(); // 先停发送，免得回复后面还跟着 RTP
    sendResponse(200, "OK", request, {{"Session", sessionId}});
    state = SessionState::Closed;
    LOGI(kTag, "TEARDOWN：会话 %s 结束", sessionId.c_str());
    return false;
}

bool RtspSession::hasMatchingSessionId(const RtspRequest &request) const {
    // 客户端发回来的可能带 ";timeout=60"，只比较分号前面的部分
    const std::string sessionHeader = request.findHeader("session");
    return !sessionId.empty() && sessionHeader.substr(0, sessionHeader.find(';')) == sessionId;
}

std::string RtspSession::getUrlPath(const std::string &url) {
    // rtsp://host:port/path → 跳过 "rtsp://"，再找第一个 '/'
    const size_t schemeEndIndex = url.find("://");
    const size_t hostStartIndex = schemeEndIndex == std::string::npos ? 0 : schemeEndIndex + 3;
    const size_t pathStartIndex = url.find('/', hostStartIndex);
    return pathStartIndex == std::string::npos ? std::string() : url.substr(pathStartIndex + 1);
}

bool RtspSession::sendResponse(int statusCode, const char *reasonPhrase, const RtspRequest &request,
                               const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                               const std::string &body) {
    const std::string responseText = buildRtspResponse(statusCode, reasonPhrase, request.cseq, extraHeaders, body);
    LOGI(kTag, "回复 %s：%d %s", request.methodText.c_str(), statusCode, reasonPhrase);
    LOGD(kTag, "\n%s", responseText.c_str());
    if (faultInjection.shouldCloseAfterHalfResponse && request.method == RtspMethod::Describe) {
        // 故障注入：DESCRIBE 的回复只发前一半就断开，客户端收到半截回复
        LOGW(kTag, "故障注入：回复只发 %zu / %zu 字节就断开", responseText.size() / 2, responseText.size());
        sendBytesLocked(reinterpret_cast<const uint8_t *>(responseText.data()), responseText.size() / 2);
        return false;
    }
    return sendBytesLocked(reinterpret_cast<const uint8_t *>(responseText.data()), responseText.size());
}

bool RtspSession::sendBytesLocked(const uint8_t *data, size_t sizeBytes) {
    std::lock_guard<std::mutex> writeLock(socketWriteMutex);
    return sendAll(socketFd, data, sizeBytes);
}

void RtspSession::stopStreamSender() {
    if (streamSenderPtr) {
        streamSenderPtr->stop();
        streamSenderPtr.reset();
    }
}

void RtspSession::closeConnectionAfterStreamEnd() {
    LOGI(kTag, "源读完了（或出错），关闭连接");
    // SHUT_RDWR：两个方向都关。对方收到 FIN；本端阻塞在 recv 的会话线程立即返回 0
    shutdown(socketFd, SHUT_RDWR);
}
