//
// Created by DEV on 2026/12/15.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "media/parameter_sets.h"
#include "rtsp_request.h"
enum class SessionState { Init, Ready, Playing, Closed };

/**
 * 一个客户端连接：读请求->按照状态机回复。
 */
class RtspSession {
public:
    RtspSession(int requestedSocketFd, const StreamDescription &requestedStream);
    ~RtspSession();
    RtspSession(const RtspSession &) = delete;
    RtspSession &operator=(const RtspSession &) = delete;

    void runRequestLoop();


private:
    bool handleRequest(const RtspRequest &request);
    bool handleOptions(const RtspRequest &request);
    bool handleDescribe(const RtspRequest &request);
    bool handleSetup(const RtspRequest &request);
    bool handlePlay(const RtspRequest &request);
    bool handleTeardown(const RtspRequest &request);


    bool hasMatchingSessionId(const RtspRequest &request) const;

    static std::string getUrlPath(const std::string &url);
    bool sendResponse(int statusCode, const char *reasonPhrase, const RtspRequest &request,
                      const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                      const std::string &body = std::string());

    /**
     * 加锁发送
     * @param data
     * @param sizeBytes
     * @return
     */
    bool sendBytesLocked(const uint8_t *data, size_t sizeBytes);
    /**
     * @brief 把收到的、开头是 '$' 的 interleaved 帧（客户端发来的 RTCP 等）丢掉
     * @return true = 丢掉了一帧（或者还没收全，等下次）；false = 开头不是 '$'
     * @note 格式：'$' + 1 字节通道号 + 2 字节长度（大端）+ 数据
     */
    bool discardInterleavedFrame(bool &isFrameIncomplete); // 引用：函数里写的结果要传回给调用方

    int socketFd;
    StreamDescription stream;
    SessionState state = SessionState::Init;
    std::string sessionId;
    std::string transportReply;
    std::string receivedText;
    std::mutex socketWriteMutex;
};
