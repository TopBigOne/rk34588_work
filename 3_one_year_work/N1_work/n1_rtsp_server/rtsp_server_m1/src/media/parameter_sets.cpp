#include "media/parameter_sets.h"

#include "media/annexb_nal_splitter.h"

// 说明见 parameter_sets.h
bool findParameterSets(VideoCodec codec, const uint8_t *streamData, size_t streamSizeBytes,
                       ParameterSets &outputSets) {
    outputSets = ParameterSets{};
    // 第 1 步 按起始码切出所有 NAL
    std::vector<NalView> nals;
    splitAnnexBNals(streamData, streamSizeBytes, nals);
    // 第 2 步 看每个 NAL 的类型（NAL 头位布局见 nal_unit.h），是 VPS / SPS / PPS 就拷贝出来
    for (const NalView &nal : nals) {
        std::vector<uint8_t> *targetSet = nullptr;
        if (codec == VideoCodec::H264) {
            const int nalType = nal.data[0] & 0x1F;
            if (nalType == 7) {
                targetSet = &outputSets.sps;
            } else if (nalType == 8) {
                targetSet = &outputSets.pps;
            }
        } else {
            const int nalType = (nal.data[0] >> 1) & 0x3F;
            if (nalType == 32) {
                targetSet = &outputSets.vps;
            } else if (nalType == 33) {
                targetSet = &outputSets.sps;
            } else if (nalType == 34) {
                targetSet = &outputSets.pps;
            }
        }
        // 只要每种的第一个（文件里每个 IDR 前都会重复一遍，内容相同）
        if (targetSet != nullptr && targetSet->empty()) {
            targetSet->assign(nal.data, nal.data + nal.sizeBytes);
        }
    }
    // 第 3 步 H.264 要 SPS + PPS；H.265 还要 VPS
    const bool hasVpsIfNeeded = codec == VideoCodec::H264 || !outputSets.vps.empty();
    return hasVpsIfNeeded && !outputSets.sps.empty() && !outputSets.pps.empty();
}
