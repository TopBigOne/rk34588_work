#pragma once

#include <cstddef>
#include <cstdint>

inline constexpr size_t kRtpHeaderBytes = 12;

// 写 12 字节 RTP 头（RFC 3550 5.1：V=2，无 padding、无扩展、无 CSRC），返回 12
size_t writeRtpHeader(uint8_t *outBuf, uint8_t payloadType, bool isMarker, uint16_t sequenceNumber, uint32_t timestamp,
                      uint32_t ssrc);
