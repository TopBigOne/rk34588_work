// 解析收到的 RTCP 反馈：NACK（PT 205 传输层反馈，FMT 1）、PLI（PT 206 载荷相关反馈，FMT 1）、FIR（PT 206，FMT 4）。
// 不依赖 libdatachannel，Mac 上能单测
#pragma once

#include <cstddef>
#include <cstdint>

struct RtcpFeedbackCounts {
    int64_t nackPacketCount = 0;     // 收到几个 NACK 包
    int64_t nackedSequenceCount = 0; // NACK 里一共要求重发几个序号
    int64_t pliCount = 0;            // 收到几个 PLI（FIR 也算进来：两者都是“要关键帧”）
};

// data 可能是好几个 RTCP 包拼成的复合包（RFC 3550 6.1）。格式不对的部分直接停止解析
void countRtcpFeedback(const uint8_t *data, size_t sizeBytes, RtcpFeedbackCounts &counts);
