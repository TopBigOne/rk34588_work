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
 */
class StreamSender {
public:
    /**
     * @brief 生成随机 SSRC、初始序号、初始时间戳（PLAY 回复的 RTP-Info 要用）
     * @param[in] requestedCodec 编码格式
     */
    explicit StreamSender(VideoCodec requestedCodec);
    ~StreamSender();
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
     */
    void stop();

    uint16_t getInitialSequenceNumber() const;
    uint32_t getInitialRtpTimestamp() const;

private:
    /**
     * @brief 线程函数：节流 → 一帧的所有 NAL 打包 → 拼成一块 → 一次发出
     */
    void runSendLoop();

    VideoCodec codec;
    uint32_t ssrc;
    uint16_t initialSequenceNumber;
    uint32_t initialRtpTimestamp;

    const std::vector<AccessUnit> *accessUnits = nullptr;
    uint8_t rtpChannel = 0;
    SendBytesFunction sendBytes;
    StreamEndFunction onStreamEnd;
    std::atomic<bool> isStopRequested{false};
    std::thread sendThread;
};
