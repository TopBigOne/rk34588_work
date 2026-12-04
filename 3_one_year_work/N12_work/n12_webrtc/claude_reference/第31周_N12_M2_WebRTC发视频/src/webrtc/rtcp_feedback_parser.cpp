#include "webrtc/rtcp_feedback_parser.h"

void countRtcpFeedback(const uint8_t *data, size_t sizeBytes, RtcpFeedbackCounts &counts) {
    size_t offset = 0;
    // 每个 RTCP 包头 4 字节：V(2) P(1) FMT/RC(5) | PT(8) | length(16，单位 4 字节，不含头这 4 字节)
    while (offset + 4 <= sizeBytes) {
        const uint8_t version = data[offset] >> 6;
        const uint8_t feedbackType = data[offset] & 0x1F;
        const uint8_t packetType = data[offset + 1];
        const size_t packetBytes = (static_cast<size_t>(data[offset + 2]) << 8 | data[offset + 3]) * 4 + 4;
        if (version != 2 || offset + packetBytes > sizeBytes) {
            return;
        }
        if (packetType == 205 && feedbackType == 1) {
            // 通用 NACK：头 4 + 发送方 SSRC 4 + 媒体源 SSRC 4，后面每 4 字节一项：PID(16) + BLP(16)
            // PID 是丢的第一个序号，BLP 的第 i 位 = 1 表示 PID+i+1 也丢了
            ++counts.nackPacketCount;
            for (size_t itemOffset = offset + 12; itemOffset + 4 <= offset + packetBytes; itemOffset += 4) {
                uint16_t lostBitmask = static_cast<uint16_t>(data[itemOffset + 2] << 8 | data[itemOffset + 3]);
                int lostCount = 1;
                while (lostBitmask != 0) {
                    lostCount += lostBitmask & 1;
                    lostBitmask >>= 1;
                }
                counts.nackedSequenceCount += lostCount;
            }
        } else if (packetType == 206 && (feedbackType == 1 || feedbackType == 4)) {
            ++counts.pliCount;
        } else if (packetType == 192) {
            ++counts.pliCount; // RFC 2032 的老 FIR（PT 192），浏览器基本不用（推断）
        }
        offset += packetBytes;
    }
}
