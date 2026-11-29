// MPEG-TS 封装（只有一路 H.264 视频）：PAT、PMT、PES、PCR → 188 字节的 TS 包。只拼字节，不碰文件
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "common/video_codec.h"
#include "source/access_unit_source.h"

inline constexpr size_t kTsPacketBytes = 188;
inline constexpr uint8_t kTsSyncByte = 0x47;
inline constexpr uint16_t kTsPatPid = 0x0000;   // 标准规定
inline constexpr uint16_t kTsPmtPid = 0x1000;   // 自己定，照 FFmpeg 默认值（mpegtsenc.c）
inline constexpr uint16_t kTsVideoPid = 0x0100; // 同上
inline constexpr uint8_t kTsStreamTypeH264 = 0x1B;
// 写进 PES 的 PTS = 我们的 PTS + 这个偏移（1.4 秒，FFmpeg 输出的 TS 一般也从 1.4 秒开始，推断）；
// PCR 比 PTS 早 0.7 秒：解码器按 PCR 走时钟，PTS 到了才显示，中间这段就是允许的缓冲
inline constexpr int64_t kTsPtsOffset90kHz = 126000;
inline constexpr int64_t kTsPcrLeadOfPts90kHz = 63000;

class TsMuxer {
public:
    explicit TsMuxer(const ParameterSets &requestedParameterSets) : parameterSets(requestedParameterSets) {}

    void writePatAndPmt(std::vector<uint8_t> &tsBytes); // 追加 2 个 188 字节包
    // 追加若干 188 字节包。pts90kHz 从 0 开始（内部加 kTsPtsOffset90kHz）。
    // 每帧前补 AUD；关键帧里没有 SPS/PPS 时补上（每个分片都要能单独解码）
    void writeVideoAccessUnit(const AccessUnit &accessUnit, int64_t pts90kHz, bool shouldWritePcr,
                              std::vector<uint8_t> &tsBytes);

private:
    void writePsiSection(uint16_t pid, const std::vector<uint8_t> &section, std::vector<uint8_t> &tsBytes);
    uint8_t takeContinuityCounter(uint16_t pid);

    ParameterSets parameterSets;
    uint8_t patContinuityCounter = 0; // 每个 PID 各自 4 位循环计数，接收端靠它发现丢包
    uint8_t pmtContinuityCounter = 0;
    uint8_t videoContinuityCounter = 0;
};
