// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/source/h264_nal_utils.cpp
#include "source/h264_nal_utils.h"

namespace {

// 从 searchStart 起找下一个 00 00 01，返回 01 后面那个字节的位置；找不到返回 sizeBytes
size_t findNextNalStart(const uint8_t *data, size_t sizeBytes, size_t searchStart) {
    for (size_t offset = searchStart; offset + 3 <= sizeBytes; ++offset) {
        if (data[offset] == 0 && data[offset + 1] == 0 && data[offset + 2] == 1) {
            return offset + 3;
        }
    }
    return sizeBytes;
}

} // namespace

std::vector<NalUnitView> splitAnnexBNalUnits(const uint8_t *data, size_t sizeBytes) {
    std::vector<NalUnitView> nalUnits;
    size_t nalStart = findNextNalStart(data, sizeBytes, 0);
    while (nalStart < sizeBytes) {
        const size_t nextNalStart = findNextNalStart(data, sizeBytes, nalStart);
        // 下一个起始码前面的 00（00 00 01 前面可能还有一个 0，凑成 4 字节起始码）不属于这个 NAL
        size_t nalEnd = nextNalStart < sizeBytes ? nextNalStart - 3 : sizeBytes;
        while (nalEnd > nalStart && data[nalEnd - 1] == 0) {
            --nalEnd;
        }
        if (nalEnd > nalStart) {
            nalUnits.push_back({data + nalStart, nalEnd - nalStart});
        }
        nalStart = nextNalStart;
    }
    return nalUnits;
}
