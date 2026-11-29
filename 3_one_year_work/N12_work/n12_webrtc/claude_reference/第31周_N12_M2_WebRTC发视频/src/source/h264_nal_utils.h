// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/source/h264_nal_utils.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace h264_nal_type {
inline constexpr int kNonIdrSlice = 1;
inline constexpr int kIdrSlice = 5;
inline constexpr int kSei = 6;
inline constexpr int kSps = 7;
inline constexpr int kPps = 8;
inline constexpr int kAccessUnitDelimiter = 9;
} // namespace h264_nal_type

struct NalUnitView {
    const uint8_t *data = nullptr; // 不含起始码，data[0] 是 NAL 头
    size_t sizeBytes = 0;
};

// 按 00 00 01 / 00 00 00 01 切开 Annex-B 码流
std::vector<NalUnitView> splitAnnexBNalUnits(const uint8_t *data, size_t sizeBytes);

inline int getH264NalType(const uint8_t *nalData) { return nalData[0] & 0x1F; }

inline bool isH264SliceNal(int nalType) {
    return nalType == h264_nal_type::kNonIdrSlice || nalType == h264_nal_type::kIdrSlice;
}

// first_mb_in_slice == 0 表示一帧的第一个 slice。它是 ue(v)，值为 0 时编码成 1 个比特 "1"，
// 所以只看 NAL 头后面那个字节的最高位
inline bool isFirstSliceOfPicture(const uint8_t *nalData, size_t sizeBytes) {
    return sizeBytes >= 2 && (nalData[1] & 0x80) != 0;
}
