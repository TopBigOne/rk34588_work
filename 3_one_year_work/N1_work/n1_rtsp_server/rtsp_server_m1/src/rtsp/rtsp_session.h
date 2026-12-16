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

#include "media/parameter_sets.h"
#include "pipeline/stream_sender.h"
#include "source/access_unit_source.h"
#include "rtsp_request.h"

/**
 * RTSP 会话的状态（RFC 2326 附录 A.2 的服务端状态机，去掉了本工程不支持的 PAUSE、RECORD）：
 *
 *   Init ──SETUP──▶ Ready ──PLAY──▶ Playing
 *    │                │                │
 *    └────────────────┴──TEARDOWN──────┴──▶ Closed（会话结束，断开连接）
 *
 * - Init：刚连上，还没 SETUP。OPTIONS、DESCRIBE 在任何状态都能做，不改状态
 * - Ready：SETUP 成功，已经分配了 Session、商量好了通道号，等 PLAY
 * - Playing：PLAY 成功，发送线程在发 RTP
 * - Closed：TEARDOWN 了，请求循环退出
 * 在不允许的状态收到请求（例如 Init 时 PLAY）回 455 Method Not Valid in This State
 */
enum class SessionState { Init, Ready, Playing, Closed };

/**
 * 一个客户端连接：读请求 → 按状态机回复。
 * M2 起：PLAY 时起一个发送线程（StreamSender）发 RTP；会话线程继续读 socket（TEARDOWN、保活 OPTIONS、客户端的 '$' 帧）。
 *
 * 同一条 TCP 连接上跑两种数据（RTSP 1.0 的 interleaved 方式，RFC 2326 第 10.12 节）：
 * - RTSP 文本：请求和回复，以字母开头
 * - '$' 帧：'$' + 1 字节通道号 + 2 字节长度 + RTP/RTCP 包，二进制
 * 接收端看第一个字节区分两者
 */
class RtspSession {
public:
    /**
     * @brief 接管一个已连接的 socket
     * @param[in] requestedSocketFd    已 accept 的 TCP 连接；本对象析构时 close
     * @param[in] requestedStream      本服务提供的流（名字、编码格式、参数集），拷贝一份
     * @param[in] requestedSource      码流源：PLAY 后发送线程从这里一帧帧读（只存指针，由调用方持有，会话结束前不能释放）；
     *                                 nullptr = 只走信令、不发数据（m1）
     */
    RtspSession(int requestedSocketFd, const StreamDescription &requestedStream, AccessUnitSource *requestedSource);
    /**
     * @brief 先停发送线程，再 close socket
     * @note 顺序不能反：发送线程还在用 socketFd 发 RTP，先 close 的话 fd 号可能被新连接复用，RTP 发到别人那里
     */
    ~RtspSession();
    // 不能拷贝：对象独占一个 socket 和一个发送线程，拷贝出两份会 close 两次
    RtspSession(const RtspSession &) = delete;
    RtspSession &operator=(const RtspSession &) = delete;

    /**
     * @brief 请求循环：反复“处理缓冲区里的完整请求 → recv 更多字节”，直到会话结束
     * @return 无
     * @note 阻塞，直到下面任一情况才返回：客户端断开（recv 返回 0）、recv 出错、收到格式不对的请求（回 400）、
     *       TEARDOWN、某个回复发不出去。调用方返回后销毁本对象
     */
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
    // 下面 6 个 handleXxx 的返回值都一样：true = 会话继续；false = 会话结束（回复发不出去，或者 TEARDOWN）

    /**
     * @brief 打印请求，按方法分给下面的 handleXxx；不认识的方法回 501 Not Implemented
     * @param[in] request 解析好的请求
     * @return true = 会话继续；false = 会话结束
     */
    bool handleRequest(const RtspRequest &request);

    /**
     * @brief OPTIONS（RFC 2326 第 10.1 节）：回 200，Public 头列出支持的方法
     * @param[in] request 请求
     * @return true = 会话继续；false = 回复发不出去
     * @note 任何状态都能收到；ffplay 播放中也会定时发 OPTIONS 当保活（因为 Public 里没有 GET_PARAMETER）
     */
    bool handleOptions(const RtspRequest &request);

    /**
     * @brief DESCRIBE（RFC 2326 第 10.2 节）：URL 里的流名对得上就回 200 + SDP
     * @param[in] request 请求，URL 形如 rtsp://host:8554/aaa.264
     * @return true = 会话继续；false = 回复发不出去
     * @note 回复带 Content-Base（客户端拼 SETUP URL 的基准）和 Content-Type: application/sdp；流名不对回 404
     */
    bool handleDescribe(const RtspRequest &request);

    /**
     * @brief SETUP（RFC 2326 第 10.4 节）：商量传输方式，分配 Session，状态 Init/Ready → Ready
     * @param[in] request 请求，URL 是 Content-Base + track0；Transport 头形如 RTP/AVP/TCP;unicast;interleaved=0-1
     * @return true = 会话继续；false = 回复发不出去
     * @note 只接受 RTP/AVP/TCP + interleaved，否则回 461；回复的 Session 头带 timeout（秒），
     *       客户端要在这个时间内发请求保活
     */
    bool handleSetup(const RtspRequest &request);

    /**
     * @brief PLAY（RFC 2326 第 10.5 节）：回 200（带 Range、RTP-Info），然后启动发送线程，状态 Ready → Playing
     * @param[in] request 请求，必须带 SETUP 时分配的 Session
     * @return true = 会话继续；false = 回复发不出去
     * @note 已经在 Playing 时只回 200，不重新开始发；m1 没有码流源（source 为 nullptr）时只回复不发
     */
    bool handlePlay(const RtspRequest &request);

    /**
     * @brief TEARDOWN（RFC 2326 第 10.7 节）：停发送线程，回 200，状态 → Closed
     * @param[in] request 请求，必须带 Session
     * @return Session 对不上时回 454 后返回 true（会话继续）；否则返回 false（会话结束）
     */
    bool handleTeardown(const RtspRequest &request);

    /**
     * @brief 请求的 Session 头是不是本会话的（RFC 2326 第 12.37 节）
     * @param[in] request 请求
     * @return true = 已经分配了 Session 且请求里的一样；false = 还没 SETUP，或请求没带 / 带错 Session
     * @note 只比较分号前面的 id，客户端可能原样带回 ";timeout=60"
     */
    bool hasMatchingSessionId(const RtspRequest &request) const;

    /**
     * @brief 取 URL 里 host:port 后面的路径（不带开头的 '/'）
     * @param[in] url 例如 rtsp://127.0.0.1:8554/aaa.264/track0
     * @return 例如 "aaa.264/track0"；URL 里没有路径时返回空字符串
     */
    static std::string getUrlPath(const std::string &url);

    /**
     * @brief 拼回复（自动带上请求的 CSeq）、打日志、加锁发出
     * @param[in] statusCode   状态码，例如 200
     * @param[in] reasonPhrase 原因短语，例如 "OK"
     * @param[in] request      对应的请求，取它的 CSeq 和方法名
     * @param[in] extraHeaders 额外的头（名字，值）
     * @param[in] body         正文，默认没有
     * @return true = 发出去了；false = 发送失败（对方断开等）
     */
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
     * @brief 源读完（文件不循环时播完）或读源出错时由发送线程调用：shutdown socket，会话线程阻塞着的 recv 随即返回 0，会话结束
     * @return 无
     * @note 只 shutdown 不 close：fd 仍归会话所有，析构时再 close，避免 fd 被别的连接复用后误关
     */
    void closeConnectionAfterStreamEnd();

    /**
     * @brief 把收到的、开头是 '$' 的 interleaved 帧（客户端发来的 RTCP 等）丢掉
     * @param[out] isFrameIncomplete true = 开头是 '$' 但这一帧还没收全，调用方要等下一次 recv
     * @return true = 开头是 '$'（丢掉了一帧，或者还没收全）；false = 开头不是 '$'，应当按 RTSP 请求解析
     * @note 格式（RFC 2326 第 10.12 节）：'$' + 1 字节通道号 + 2 字节长度（大端）+ 数据。
     *       客户端（例如 VLC）可能在通道 1 上发 RTCP 接收报告（推断，本工程还没实测），本工程不处理 RTCP，直接丢；
     *       不丢的话它会卡在缓冲区开头，被当成坏请求
     */
    bool discardInterleavedFrame(bool &isFrameIncomplete); // 引用：函数里写的结果要传回给调用方

    int socketFd;            // 已连接的 TCP socket，本对象独占，析构时 close
    StreamDescription stream; // 本服务提供的流：名字（URL 路径）、编码、SPS/PPS
    SessionState state = SessionState::Init;
    std::string sessionId;   // SETUP 时生成的 8 位十六进制随机数；空 = 还没 SETUP
    std::string transportReply; // SETUP 回复的 Transport 头的值，例如 RTP/AVP/TCP;unicast;interleaved=0-1
    uint8_t rtpChannel = 0;                        // SETUP 里 interleaved=0-1 的 0：RTP 走这个通道
    AccessUnitSource *source;                      // 码流源（调用方持有）；nullptr = m1，不发数据
    std::unique_ptr<StreamSender> streamSenderPtr; // PLAY 时创建，TEARDOWN / 析构时停掉
    // 已收到、还没处理的字节。TCP 没有消息边界，半个请求先放这里，下次 recv 拼上再解析
    std::string receivedText;
    std::mutex socketWriteMutex; // 保护 socket 的写：会话线程发 RTSP 回复，发送线程发 RTP，同一时刻只能一个写
};
