#include "mux/avc_decoder_config.h"

#include "common/byte_writer.h"
#include "source/h264_nal_utils.h"

std::vector<uint8_t> buildAvcDecoderConfigurationRecord(const ParameterSets &parameterSets) {
    const std::vector<uint8_t> &sps = parameterSets.sps;
    const std::vector<uint8_t> &pps = parameterSets.pps;
    std::vector<uint8_t> recordBytes;
    if (sps.size() < 4 || pps.empty()) {
        return recordBytes;
    }
    appendU8(recordBytes, 1);      // configurationVersion
    appendU8(recordBytes, sps[1]); // AVCProfileIndication：直接抄 SPS 的 profile_idc
    appendU8(recordBytes, sps[2]); // profile_compatibility：SPS 的 constraint_set 标志
    appendU8(recordBytes, sps[3]); // AVCLevelIndication：SPS 的 level_idc
    appendU8(recordBytes, 0xFF);   // 6 位保留(全 1) + lengthSizeMinusOne = 3（NAL 长度用 4 字节）
    appendU8(recordBytes, 0xE1);   // 3 位保留(全 1) + SPS 个数 = 1
    appendU16BigEndian(recordBytes, static_cast<uint32_t>(sps.size()));
    appendBytes(recordBytes, sps);
    appendU8(recordBytes, 1); // PPS 个数
    appendU16BigEndian(recordBytes, static_cast<uint32_t>(pps.size()));
    appendBytes(recordBytes, pps);
    // profile 100（High）以上后面还有 chroma_format 等扩展字段；测试流是 Baseline，不写（推断：flv.js、FFmpeg 都不强求）
    return recordBytes;
}

std::vector<uint8_t> convertAccessUnitToAvcc(const AccessUnit &accessUnit, bool shouldSkipParameterSets) {
    std::vector<uint8_t> avccBytes;
    for (const std::vector<uint8_t> &nalBytes : accessUnit.nalUnits) {
        const int nalType = getH264NalType(nalBytes.data());
        if (shouldSkipParameterSets && (nalType == h264_nal_type::kSps || nalType == h264_nal_type::kPps)) {
            continue;
        }
        appendU32BigEndian(avccBytes, static_cast<uint32_t>(nalBytes.size()));
        appendBytes(avccBytes, nalBytes);
    }
    return avccBytes;
}
