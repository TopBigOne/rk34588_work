#include "source/annexb_frame_builder.h"

#include "common/byte_writer.h"
#include "source/h264_nal_utils.h"

namespace {

void appendNalWithStartCode(const std::vector<uint8_t> &nalBytes, std::vector<uint8_t> &annexBBytes) {
    appendU32BigEndian(annexBBytes, 0x00000001);
    appendBytes(annexBBytes, nalBytes);
}

} // namespace

void buildAnnexBFrame(const AccessUnit &unit, const ParameterSets &parameterSets, std::vector<uint8_t> &annexBBytes) {
    annexBBytes.clear();
    if (unit.isKeyFrame) {
        bool hasSps = false;
        bool hasPps = false;
        for (const std::vector<uint8_t> &nalBytes : unit.nalUnits) {
            const int nalType = nalBytes.empty() ? 0 : getH264NalType(nalBytes.data());
            hasSps = hasSps || nalType == h264_nal_type::kSps;
            hasPps = hasPps || nalType == h264_nal_type::kPps;
        }
        if (!hasSps && !parameterSets.sps.empty()) {
            appendNalWithStartCode(parameterSets.sps, annexBBytes);
        }
        if (!hasPps && !parameterSets.pps.empty()) {
            appendNalWithStartCode(parameterSets.pps, annexBBytes);
        }
    }
    for (const std::vector<uint8_t> &nalBytes : unit.nalUnits) {
        appendNalWithStartCode(nalBytes, annexBBytes);
    }
}
