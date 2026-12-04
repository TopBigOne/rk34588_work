// 测试用：发送端按比例丢 RTP 包，模拟弱网（Mac 的 Network Link Conditioner 管不到时的退路，见计划第 6 节）。
// 挂在处理链最后：RtcpNackResponder 已经把包存下来了，所以浏览器发 NACK 后还能重传（重传不经过这里）。
// 只丢 RTP，不丢 RTCP（SR）
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <random>

#include <rtc/rtc.hpp>

class RtpPacketDropper final : public rtc::MediaHandler {
public:
    explicit RtpPacketDropper(double requestedDropPercent);
    void outgoing(rtc::message_vector &messages, const rtc::message_callback &send) override;

    int64_t getDroppedCount() const { return droppedCount; }
    int64_t getPassedCount() const { return passedCount; }

private:
    const double dropPercent;
    std::mutex randomMutex;
    std::mt19937 randomEngine{12345}; // 固定种子：每次实验丢的位置一样，方便对比
    std::atomic<int64_t> droppedCount{0};
    std::atomic<int64_t> passedCount{0};
};

// RTP 和 RTCP 走同一个端口（rtcp-mux），按第 2 个字节区分：RTCP 的包类型是 192～223（RFC 5761 第 4 节）
bool isRtcpPacket(const uint8_t *data, size_t sizeBytes);
