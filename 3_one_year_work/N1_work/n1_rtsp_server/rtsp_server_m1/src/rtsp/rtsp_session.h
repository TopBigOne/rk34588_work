//
// Created by DEV on 2026/12/15.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "media/access_unit.h"
#include "media/parameter_sets.h"
#include "pipeline/stream_sender.h"
#include "rtsp_request.h"
enum class SessionState { Init, Ready, Playing, Closed };

/**
 * 一个客户端连接：读请求->按照状态机回复。
 * M2 起：PLAY 时起一个发送线程（StreamSender）发 RTP；会话线程继续读 socket（TEARDOWN、保活 OPTIONS、客户端的 '$' 帧）。
 */
class RtspSession {
public:
    /**
     * @brief 接管一个已连接的 socket
     * @param[in] requestedSocketFd    已 accept 的 TCP 连接；本对象析构时 close
     * @param[in] requestedStream      本服务提供的流（名字、编码格式、参数集），拷贝一份
     * @param[in] requestedAccessUnits 要发的帧（只存引用，由调用方持有，会话结束前不能释放）；m1 传空列表
     */
    RtspSession(int requestedSocketFd, const StreamDescription &requestedStream,
                const std::vector<AccessUnit> &requestedAccessUnits);
    ~RtspSession();
    RtspSession(const RtspSession &) = delete;
    RtspSession &operator=(const RtspSession &) = delete;

    void runRequestLoop();

    /**
     * @brief 加锁发送：会话线程（RTSP 回复）和发送线程（RTP）写同一个 socket，必须串起来，
     *        否则一条 RTSP 回复可能插进一个 '$' 帧中间，客户端拆包错位
     * @param[in] data      要发的字节
     * @param[in] sizeBytes 字节数
     * @return true = 全部发出；false = 发送失败（对方断开等）
     * @note M2 起发送线程要调它，所以从 private 挪到 public
     */
    bool sendBytesLocked(const uint8_t *data, size_t sizeBytes);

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
     * @brief 停掉发送线程（如果有）：设停止标志并等线程结束（join）
     * @return 无
     * @note 可以重复调用；析构和 TEARDOWN 都会调
     */
    void stopStreamSender();

    /**
     * @brief 文件发完时由发送线程调用：shutdown socket，会话线程阻塞着的 recv 随即返回 0，会话结束
     * @return 无
     * @note 只 shutdown 不 close：fd 仍归会话所有，析构时再 close，避免 fd 被别的连接复用后误关
     */
    void closeConnectionAfterStreamEnd();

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
    uint8_t rtpChannel = 0;                        // SETUP 里 interleaved=0-1 的 0：RTP 走这个通道
    const std::vector<AccessUnit> &accessUnits;    // 要发的帧（引用，调用方持有）
    std::unique_ptr<StreamSender> streamSenderPtr; // PLAY 时创建，TEARDOWN / 析构时停掉
    std::string receivedText;
    std::mutex socketWriteMutex;
};
