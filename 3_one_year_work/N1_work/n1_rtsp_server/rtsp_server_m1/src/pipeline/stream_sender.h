#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

#include "media/access_unit.h"
#include "media/video_codec.h"

// 发送线程把 interleaved 帧交给会话发：会话加锁写 socket（和 RTSP 回复不交错）。返回 false = 发送失败
using SendBytesFunction = std::function<bool(const uint8_t *data, size_t sizeBytes)>;
// 文件发完时调一次（会话据此关闭连接）
using StreamEndFunction = std::function<void()>;

/**
 * 单客户端发送线程（M2）：按 30 fps 把内存里的帧一帧帧打成 RTP，加 interleaved 头发出去。
 * 由 RtspSession 在 PLAY 时创建并 start，TEARDOWN / 断开时 stop。
 *
 * 为了不让 pipeline 和 rtsp 互相 include，发送和“发完了”都通过回调交给会话。
 *
 * 每一帧在线上的样子（一帧 = 若干个 RTP 包，每个包前面加 4 字节 '$' 头，拼成一块一次 send）：
 *   ['$' 通道 长度][RTP 头 seq=n   ts=T M=0][负载] ['$' 通道 长度][RTP 头 seq=n+1 ts=T M=0][负载] ...
 *   ['$' 通道 长度][RTP 头 seq=n+k ts=T M=1][负载]        ← 这一帧最后一个包 M=1
 * 下一帧：seq 接着 +1，ts = T + 3000（90 kHz 时钟 / 30 fps）
 */
class StreamSender {
public:
    /**
     * @brief 生成随机 SSRC、初始序号、初始时间戳（PLAY 回复的 RTP-Info 要用）
     * @param[in] requestedCodec 编码格式
     * @note 只生成随机数，不起线程；线程由 start 起
     */
    explicit StreamSender(VideoCodec requestedCodec);

    /**
     * @brief 析构前先 stop：std::thread 对象析构时线程还在跑（joinable）会直接 std::terminate，程序崩掉
     */
    ~StreamSender();
    // 不能拷贝：对象里有一个线程，线程函数用的是 this 指针
    StreamSender(const StreamSender &) = delete;
    StreamSender &operator=(const StreamSender &) = delete;

    /**
     * @brief 起发送线程
     * @param[in] requestedAccessUnits 要发的帧（由调用方持有，发送期间不能释放）
     * @param[in] requestedRtpChannel  RTP 的 interleaved 通道号（SETUP 时客户端给的，一般 0）
     * @param[in] requestedSendBytes   发字节的回调
     * @param[in] requestedOnStreamEnd 发完最后一帧后调用（被 stop 打断时不调用）
     * @return true = 线程起来了
     */
    bool start(const std::vector<AccessUnit> &requestedAccessUnits, uint8_t requestedRtpChannel,
               SendBytesFunction requestedSendBytes, StreamEndFunction requestedOnStreamEnd);

    /**
     * @brief 让线程退出并等它结束（join）。可以重复调用
     * @return 无
     * @note 线程每帧开头才检查一次停止标志，所以要等它睡完、发完当前这一帧（正常是一帧左右，约 33 ms；
     *       客户端不收数据、send 阻塞时会更久，推断，没实测）
     */
    void stop();

    /**
     * @brief 第一个 RTP 包的序号，PLAY 回复的 RTP-Info 里的 seq=
     * @return 构造时生成的随机数
     */
    uint16_t getInitialSequenceNumber() const;

    /**
     * @brief 第一帧的 RTP 时间戳，PLAY 回复的 RTP-Info 里的 rtptime=
     * @return 构造时生成的随机数
     */
    uint32_t getInitialRtpTimestamp() const;

private:
    /**
     * @brief 线程函数：节流 → 一帧的所有 NAL 打包 → 拼成一块 → 一次发出
     * @return 无
     * @note 正常发完最后一帧时调 onStreamEnd；被 stop 打断或发送失败时不调
     */
    void runSendLoop();

    VideoCodec codec;
    uint32_t ssrc;                  // RTP 头的 SSRC（RFC 3550 第 8 节）：标识“这是哪一路流”，一路流内不变
    uint16_t initialSequenceNumber; // 第一个包的序号，之后每个包 +1
    uint32_t initialRtpTimestamp;   // 第一帧的 RTP 时间戳，之后每帧 +3000

    const std::vector<AccessUnit> *accessUnits = nullptr; // 要发的帧，调用方持有；start 前为空
    uint8_t rtpChannel = 0;         // '$' 头里的通道号，SETUP 时客户端给的 interleaved=0-1 里的 0
    SendBytesFunction sendBytes;    // 发字节的回调（会话的加锁发送）
    StreamEndFunction onStreamEnd;  // 发完的回调（会话 shutdown 连接）
    // 停止标志：会话线程写、发送线程读，两个线程同时访问，所以用 atomic，保证读到的是最新值
    std::atomic<bool> isStopRequested{false};
    std::thread sendThread;         // 发送线程；start 前是空的（joinable() == false）
};
