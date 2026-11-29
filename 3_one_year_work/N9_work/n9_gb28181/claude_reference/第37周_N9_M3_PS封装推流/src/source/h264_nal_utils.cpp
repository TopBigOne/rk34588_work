// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/source/h264_nal_utils.cpp
#include "source/h264_nal_utils.h"

namespace {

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
