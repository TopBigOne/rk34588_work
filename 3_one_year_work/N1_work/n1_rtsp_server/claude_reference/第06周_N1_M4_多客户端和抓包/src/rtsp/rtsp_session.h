#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "common/fault_injection_config.h"
#include "media/parameter_sets.h"
#include "pipeline/stream_sender.h"
#include "source/access_unit_source.h"
#include "rtsp/rtsp_request.h"

// 服务端看到的会话状态（RFC 2326 附录 A.2）：
//   Init   刚连上，还没 SETUP
//   Ready  SETUP 成功，已经有 Session ID，等 PLAY
//   Playing PLAY 之后，发送线程在发 RTP
//   Closed TEARDOWN 之后
enum class SessionState { Init, Ready, Playing, Closed };

/**
 * 一个客户端连接：读请求 → 按状态机回复。m1～m3 在主线程里跑、一次一个连接；m4 每个连接一个会话线程。
 * PLAY 时起一个发送线程（StreamSender）发 RTP；会话线程继续读 socket（TEARDOWN、保活 OPTIONS、客户端的 '$' 帧）。
 */
class RtspSession {
public:
    /**
     * @brief 接管一个已连接的 socket
     * @param[in] requestedSocketFd 已 accept 的 TCP 连接；本对象析构时 close
     * @param[in] requestedStream   本服务提供的流（名字、编码格式、参数集），拷贝一份
     * @param[in] requestedSource   PLAY 后从这里读帧（由调用方持有，会话结束前不能释放）；
     *                              nullptr = 只走信令不发数据（m1）
     * @param[in] requestedFaultInjection 故障注入开关（引用，调用方保证比本对象活得久）
     */
    RtspSession(int requestedSocketFd, const StreamDescription &requestedStream, AccessUnitSource *requestedSource,
                const FaultInjectionConfig &requestedFaultInjection);
    ~RtspSession();
    RtspSession(const RtspSession &) = delete;
    RtspSession &operator=(const RtspSession &) = delete;

    /**
     * @brief 一直读、解析、回复，直到 TEARDOWN、对方断开（recv 返回 0）或出错
     * @return 无
     */
    void runRequestLoop();

    /**
     * @brief 加锁发送：会话线程（RTSP 回复）和发送线程（RTP）写同一个 socket，必须串起来，
     *        否则一条 RTSP 回复可能插进一个 '$' 帧中间，客户端拆包错位
     * @param[in] data      字节
     * @param[in] sizeBytes 字节数
     * @return true = 全部发出
     */
    bool sendBytesLocked(const uint8_t *data, size_t sizeBytes);

private:
    /**
     * @brief 处理一个请求并回复
     * @param[in] request 解析好的请求
     * @return true = 继续读下一个请求；false = 该断开了（TEARDOWN 或发送失败）
     */
    bool handleRequest(const RtspRequest &request);

    // 各方法的处理，返回值同 handleRequest
    bool handleOptions(const RtspRequest &request);
    bool handleDescribe(const RtspRequest &request);
    bool handleSetup(const RtspRequest &request);
    bool handlePlay(const RtspRequest &request);
    bool handleTeardown(const RtspRequest &request);

    /**
     * @brief 检查请求里的 Session 头和本会话的是否一致
     * @param[in] request 请求
     * @return true = 一致；false = 没带或对不上（调用方回 454）
     */
    bool hasMatchingSessionId(const RtspRequest &request) const;

    /**
     * @brief 从 URL 里取出路径部分，例如 "rtsp://localhost:8554/aaa.264/track0" → "aaa.264/track0"
     * @param[in] url 请求 URL
     * @return 路径（不带开头的 '/'）
     */
    static std::string getUrlPath(const std::string &url);

    /**
     * @brief 拼回复文本、打日志、发出去
     * @return true = 发送成功
     */
    bool sendResponse(int statusCode, const char *reasonPhrase, const RtspRequest &request,
                      const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                      const std::string &body = std::string());

    /**
     * @brief 停掉发送线程（如果有）
     */
    void stopStreamSender();

    /**
     * @brief 文件发完时由发送线程调用：shutdown socket，会话线程的 recv 随即返回 0，会话结束
     * @note 只 shutdown 不 close：fd 仍归会话所有，析构时再 close，避免 fd 被复用后误关
     */
    void closeConnectionAfterStreamEnd();

    /**
     * @brief 把收到的、开头是 '$' 的 interleaved 帧（客户端发来的 RTCP 等）丢掉
     * @return true = 丢掉了一帧（或者还没收全，等下次）；false = 开头不是 '$'
     * @note 格式：'$' + 1 字节通道号 + 2 字节长度（大端）+ 数据
     */
    bool discardInterleavedFrame(bool &isFrameIncomplete);

    int socketFd;
    StreamDescription stream;
    SessionState state = SessionState::Init;
    std::string sessionId;       // SETUP 时生成，8 位十六进制
    std::string transportReply;  // SETUP 回复的 Transport，例如 "RTP/AVP/TCP;unicast;interleaved=0-1"
    uint8_t rtpChannel = 0;      // interleaved=0-1 里的 0：RTP 走这个通道
    AccessUnitSource *source;
    const FaultInjectionConfig &faultInjection;
    std::unique_ptr<StreamSender> streamSenderPtr; // PLAY 时创建
    std::string receivedText;    // 收到还没处理的字节
    std::mutex socketWriteMutex; // 保护对 socketFd 的写
};
