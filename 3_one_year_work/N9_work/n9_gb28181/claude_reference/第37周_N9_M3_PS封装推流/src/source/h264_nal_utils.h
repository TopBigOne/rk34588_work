// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/source/h264_nal_utils.h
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

std::vector<NalUnitView> splitAnnexBNalUnits(const uint8_t *data, size_t sizeBytes);

inline int getH264NalType(const uint8_t *nalData) { return nalData[0] & 0x1F; }

inline bool isH264SliceNal(int nalType) {
    return nalType == h264_nal_type::kNonIdrSlice || nalType == h264_nal_type::kIdrSlice;
}

inline bool isFirstSliceOfPicture(const uint8_t *nalData, size_t sizeBytes) {
    return sizeBytes >= 2 && (nalData[1] & 0x80) != 0;
}
