#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// PS（MPEG-2 Program Stream，ISO/IEC 13818-1 2.5）里用到的起始码最后一个字节
namespace ps_start_code {
inline constexpr uint8_t kPackHeader = 0xBA;
inline constexpr uint8_t kSystemHeader = 0xBB;
inline constexpr uint8_t kProgramStreamMap = 0xBC;
inline constexpr uint8_t kVideoStream = 0xE0; // 第一路视频的 stream_id
} // namespace ps_start_code

inline constexpr uint8_t kPsStreamTypeH264 = 0x1B;
// PES_packet_length 是 16 位，最多 65535；减去 PES 头里的 3 + 5（PTS）字节，再留点余量
inline constexpr size_t kMaxPesPayloadBytes = 65000;

// 四舍五入：30 fps 时帧号 × 33333 µs 截断会让间隔在 2999 / 3000 之间跳，四舍五入后每帧正好 3000
inline uint32_t convertUsTo90kHz(int64_t timeUs) { return static_cast<uint32_t>((timeUs * 9 + 50) / 100); }

// MPEG-2 的 CRC32（多项式 0x04C11DB7，初值 0xFFFFFFFF，不反转、不异或）；PSM 末尾用。
// 性质：把末尾的 CRC 也算进去，结果是 0
uint32_t computeMpegCrc32(const uint8_t *data, size_t sizeBytes);

class PsMuxer {
public:
    // 一帧 Annex-B（关键帧要自带 SPS/PPS）→ 追加到 psBytes
    // 每帧：pack header；关键帧再加 system header + PSM；然后 1～n 个视频 PES（第一个带 PTS）
    void muxVideoFrame(const uint8_t *annexBData, size_t sizeBytes, int64_t ptsUs, bool isKeyFrame,
                       std::vector<uint8_t> &psBytes);

private:
    void appendPackHeader(uint64_t scr90kHz, std::vector<uint8_t> &psBytes) const;
    void appendSystemHeader(std::vector<uint8_t> &psBytes) const;
    void appendProgramStreamMap(std::vector<uint8_t> &psBytes);
    void appendVideoPes(const uint8_t *payload, size_t payloadBytes, bool shouldWritePts, uint64_t pts90kHz,
                        std::vector<uint8_t> &psBytes) const;

    int psmVersion = 0;
};
