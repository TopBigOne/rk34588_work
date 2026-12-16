#include "rtsp/rtsp_session.h"

#include <cerrno>
#include <charconv> // std::from_chars
#include <cstdio>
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

static std::string makeRandomSessionId() {
    std::random_device randomDevice;
    char sessionIdText[9];
    snprintf(sessionIdText, sizeof(sessionIdText), "%08X", static_cast<unsigned>(randomDevice()));
    return sessionIdText;
}

RtspSession::RtspSession(int requestedSocketFd, const StreamDescription &requestedStream,
                         const std::vector<AccessUnit> &requestedAccessUnits) :
    socketFd(requestedSocketFd), stream(requestedStream), accessUnits(requestedAccessUnits) {}

void RtspSession::runRequestLoop() {
    char recvBuffer[4096];
    while (state != SessionState::Closed) {
        // step1: 先把缓冲区里已有的完整请求都处理掉
        bool isWaitForMoreData = false;
        while (!receivedText.empty() && !isWaitForMoreData) {
            bool isFrameIncomplete = false;
            if (discardInterleavedFrame(isFrameIncomplete)) {
                isWaitForMoreData = isFrameIncomplete;
                continue;
            }
            RtspRequest request;
            size_t consumeBytes = 0;
            const RequestParseResult parseResult = parseRtspRequest(receivedText, request, consumeBytes);
            if (parseResult == RequestParseResult::NeedMoreData) {
                isWaitForMoreData = true;
            } else if (parseResult == RequestParseResult::Malformed) {
                LOGW(kTag, "收到格式不对的请求，回 400 并断开：%.80s", receivedText.c_str());
                const std::string responseText = buildRtspResponse(400, "Bad Request", -1, {}, "");
                sendBytesLocked(reinterpret_cast<const uint8_t *>(responseText.data()), responseText.size());
                return;
            } else {
                receivedText.erase(0, consumeBytes);
                if (!handleRequest(request)) {
                    return;
                }
            }
        }

        // step 2: 收更多字节
        const ssize_t receiveBytes = recv(socketFd, recvBuffer, sizeof(recvBuffer), 0);
        if (receiveBytes == 0) {
            LOGI(kTag, "recv 返回 0：连接已关闭（客户端关了，或者文件发完后服务端 shutdown 了）");
            return;
        }
        if (receiveBytes < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOGW(kTag, "recv 失败：%s", strerror(errno));
            return;
        }
        receivedText.append(recvBuffer, static_cast<size_t>(receiveBytes));
    }
}


/**
 * @brief 把收到的、开头是 '$' 的 interleaved 帧（客户端发来的 RTCP 等）丢掉
 * @return true = 丢掉了一帧（或者还没收全，等下次）；false = 开头不是 '$'
 * @note 格式：'$' + 1 字节通道号 + 2 字节长度（大端）+ 数据
 */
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
    for (const auto &[headerName, headerValue]: request.headers) {
        LOGD(kTag, "    %s: %s", headerName.c_str(), headerValue.c_str());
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
    const std::string sdpText = buildSdp(stream.codec, stream.parameterSets, kPayloadType);
    if (sdpText.empty()) {
        return sendResponse(500, "Internal Server Error", request, {});
    }
    // Content-Base：后面 SETUP 的 URL 以它为基准拼 a=control（track0）。用请求里的 URL，不写板子 IP
    std::string contentBase = request.url;
    if (contentBase.empty() || contentBase.back() != '/') { // 空字符串调 back() 是未定义行为，先判空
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
    // "0-1" → 0：from_chars 从开头读数字，读到 '-' 停下。不用 atoi：开优化后会变成 __isoc23_strtol，板子 glibc 2.37 没有
    int rtpChannelNumber = 0;
    std::from_chars(interleavedChannels.data(), interleavedChannels.data() + interleavedChannels.size(),
                    rtpChannelNumber);
    rtpChannel = static_cast<uint8_t>(rtpChannelNumber);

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
    // RTP-Info（RFC 2326 第 12.33 节）：告诉客户端第一个 RTP 包的 seq 和时间戳，对应 Range 的起点 0 秒
    streamSenderPtr = std::make_unique<StreamSender>(stream.codec);
    const std::string rtpInfo = "url=" + request.url +
                                ";seq=" + std::to_string(streamSenderPtr->getInitialSequenceNumber()) +
                                ";rtptime=" + std::to_string(streamSenderPtr->getInitialRtpTimestamp());
    // Range: npt=0.000-：从 0 秒开始播，没有结束时间。
    // 先回复再开始发 RTP：客户端要先收到 PLAY 的 200，才会去解析后面的 '$' 帧
    if (!sendResponse(200, "OK", request,
                      {{"Session", sessionId}, {"Range", "npt=0.000-"}, {"RTP-Info", rtpInfo}})) {
        return false;
    }
    state = SessionState::Playing;
    if (accessUnits.empty()) {
        LOGI(kTag, "进入 Playing。没有帧可发（m1 只走信令），客户端会停在等数据");
        return true;
    }
    // 起发送线程。两个回调：发字节走会话的加锁发送；文件发完时 shutdown 连接
    streamSenderPtr->start(
        accessUnits, rtpChannel,
        [this](const uint8_t *data, size_t sizeBytes) { return sendBytesLocked(data, sizeBytes); },
        [this]() { closeConnectionAfterStreamEnd(); });
    return true;
}
bool RtspSession::handleTeardown(const RtspRequest &request) {
    if (!hasMatchingSessionId(request)) {
        return sendResponse(454, "Session Not Found", request, {});
    }
    stopStreamSender(); // 先停发送，免得 TEARDOWN 的回复后面还跟着 RTP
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
    return sendBytesLocked(reinterpret_cast<const uint8_t *>(responseText.data()), responseText.size());
}

bool RtspSession::sendBytesLocked(const uint8_t *data, size_t sizeBytes) {
    std::lock_guard<std::mutex> writeLock(socketWriteMutex);
    return sendAll(socketFd, data, sizeBytes);
}



void RtspSession::stopStreamSender() {
    if (streamSenderPtr) {
        streamSenderPtr->stop();  // 设停止标志 + join，等发送线程真正退出
        streamSenderPtr.reset();  // 释放 StreamSender 对象
    }
}

void RtspSession::closeConnectionAfterStreamEnd() {
    LOGI(kTag, "文件发完了，关闭连接");
    // SHUT_RDWR：读写两个方向都关。对方收到 FIN；本端阻塞在 recv 的会话线程立即返回 0
    shutdown(socketFd, SHUT_RDWR);
}

RtspSession::~RtspSession() {
    // 先停发送线程（它还在用 socketFd 发 RTP），再关 socket
    stopStreamSender();
    if (socketFd >= 0) { // 0 也是合法的 fd，只有 -1 表示没有
        close(socketFd);
    }
}
