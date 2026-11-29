#include "source/h264_sps_parser.h"

#include <utility>

namespace {

// 按位读 RBSP（已经去掉防竞争字节 00 00 03 里的 03）
class BitReader {
public:
    explicit BitReader(std::vector<uint8_t> requestedBytes) : bytes(std::move(requestedBytes)) {}

    bool readBit(uint32_t &outputBit) {
        if (bitPosition >= bytes.size() * 8) {
            return false;
        }
        outputBit = (bytes[bitPosition / 8] >> (7 - bitPosition % 8)) & 1;
        ++bitPosition;
        return true;
    }
    bool readBits(int bitCount, uint32_t &outputValue) {
        outputValue = 0;
        for (int bitIndex = 0; bitIndex < bitCount; ++bitIndex) {
            uint32_t bit = 0;
            if (!readBit(bit)) {
                return false;
            }
            outputValue = outputValue << 1 | bit;
        }
        return true;
    }
    // ue(v)：指数哥伦布码。先数前导 0 的个数 n，再读 n 位，值 = 2^n - 1 + 后 n 位
    bool readUnsignedExpGolomb(uint32_t &outputValue) {
        int leadingZeroCount = 0;
        uint32_t bit = 0;
        while (readBit(bit) && bit == 0) {
            if (++leadingZeroCount > 31) {
                return false;
            }
        }
        if (bit != 1) {
            return false;
        }
        uint32_t suffix = 0;
        if (!readBits(leadingZeroCount, suffix)) {
            return false;
        }
        outputValue = (1u << leadingZeroCount) - 1 + suffix;
        return true;
    }
    bool readSignedExpGolomb(int32_t &outputValue) {
        uint32_t codeNumber = 0;
        if (!readUnsignedExpGolomb(codeNumber)) {
            return false;
        }
        outputValue = (codeNumber & 1) ? static_cast<int32_t>((codeNumber + 1) / 2) : -static_cast<int32_t>(codeNumber / 2);
        return true;
    }

private:
    std::vector<uint8_t> bytes;
    size_t bitPosition = 0;
};

bool skipScalingList(BitReader &reader, int listSize) {
    int32_t lastScale = 8;
    int32_t nextScale = 8;
    for (int index = 0; index < listSize; ++index) {
        if (nextScale != 0) {
            int32_t deltaScale = 0;
            if (!reader.readSignedExpGolomb(deltaScale)) {
                return false;
            }
            nextScale = (lastScale + deltaScale + 256) % 256;
        }
        lastScale = nextScale == 0 ? lastScale : nextScale;
    }
    return true;
}

} // namespace

bool parseH264SpsResolution(const std::vector<uint8_t> &sps, int &outputWidth, int &outputHeight) {
    if (sps.size() < 4 || (sps[0] & 0x1F) != 7) {
        return false;
    }
    // 去掉防竞争字节：00 00 03 → 00 00
    std::vector<uint8_t> rbsp;
    int zeroCount = 0;
    for (size_t index = 1; index < sps.size(); ++index) {
        if (zeroCount >= 2 && sps[index] == 3) {
            zeroCount = 0;
            continue;
        }
        zeroCount = sps[index] == 0 ? zeroCount + 1 : 0;
        rbsp.push_back(sps[index]);
    }
    BitReader reader(std::move(rbsp));
    uint32_t profileIdc = 0, unusedValue = 0;
    if (!reader.readBits(8, profileIdc) || !reader.readBits(16, unusedValue) || // profile、约束标志 + level
        !reader.readUnsignedExpGolomb(unusedValue)) {                           // seq_parameter_set_id
        return false;
    }
    uint32_t chromaFormatIdc = 1;
    static const uint32_t kHighProfiles[] = {100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135};
    bool isHighProfile = false;
    for (uint32_t highProfile : kHighProfiles) {
        isHighProfile = isHighProfile || profileIdc == highProfile;
    }
    if (isHighProfile) {
        if (!reader.readUnsignedExpGolomb(chromaFormatIdc)) {
            return false;
        }
        if (chromaFormatIdc == 3 && !reader.readBits(1, unusedValue)) { // separate_colour_plane_flag
            return false;
        }
        uint32_t hasScalingMatrix = 0;
        if (!reader.readUnsignedExpGolomb(unusedValue) || !reader.readUnsignedExpGolomb(unusedValue) || // 位深
            !reader.readBits(1, unusedValue) || !reader.readBits(1, hasScalingMatrix)) {
            return false;
        }
        if (hasScalingMatrix) {
            const int listCount = chromaFormatIdc == 3 ? 12 : 8;
            for (int listIndex = 0; listIndex < listCount; ++listIndex) {
                uint32_t isListPresent = 0;
                if (!reader.readBits(1, isListPresent) ||
                    (isListPresent && !skipScalingList(reader, listIndex < 6 ? 16 : 64))) {
                    return false;
                }
            }
        }
    }
    uint32_t pocType = 0;
    if (!reader.readUnsignedExpGolomb(unusedValue) || !reader.readUnsignedExpGolomb(pocType)) { // log2_max_frame_num
        return false;
    }
    if (pocType == 0) {
        if (!reader.readUnsignedExpGolomb(unusedValue)) {
            return false;
        }
    } else if (pocType == 1) {
        int32_t signedValue = 0;
        uint32_t cycleLength = 0;
        if (!reader.readBits(1, unusedValue) || !reader.readSignedExpGolomb(signedValue) ||
            !reader.readSignedExpGolomb(signedValue) || !reader.readUnsignedExpGolomb(cycleLength)) {
            return false;
        }
        for (uint32_t cycleIndex = 0; cycleIndex < cycleLength; ++cycleIndex) {
            if (!reader.readSignedExpGolomb(signedValue)) {
                return false;
            }
        }
    }
    uint32_t widthInMbsMinus1 = 0, heightInMapUnitsMinus1 = 0, isFrameMbsOnly = 0;
    if (!reader.readUnsignedExpGolomb(unusedValue) || !reader.readBits(1, unusedValue) || // 参考帧数、gaps 标志
        !reader.readUnsignedExpGolomb(widthInMbsMinus1) || !reader.readUnsignedExpGolomb(heightInMapUnitsMinus1) ||
        !reader.readBits(1, isFrameMbsOnly)) {
        return false;
    }
    if (!isFrameMbsOnly && !reader.readBits(1, unusedValue)) { // mb_adaptive_frame_field_flag
        return false;
    }
    uint32_t hasCropping = 0;
    if (!reader.readBits(1, unusedValue) || !reader.readBits(1, hasCropping)) { // direct_8x8_inference
        return false;
    }
    uint32_t cropLeft = 0, cropRight = 0, cropTop = 0, cropBottom = 0;
    if (hasCropping && (!reader.readUnsignedExpGolomb(cropLeft) || !reader.readUnsignedExpGolomb(cropRight) ||
                        !reader.readUnsignedExpGolomb(cropTop) || !reader.readUnsignedExpGolomb(cropBottom))) {
        return false;
    }
    // 宽高以宏块（16×16）为单位，再减去裁剪。4:2:0 时裁剪单位是 2 个像素（场编码时高度方向再 ×2）
    const uint32_t cropUnitX = chromaFormatIdc == 0 || chromaFormatIdc == 3 ? 1 : 2;
    const uint32_t cropUnitY = (chromaFormatIdc == 1 ? 2 : 1) * (isFrameMbsOnly ? 1 : 2);
    outputWidth = static_cast<int>((widthInMbsMinus1 + 1) * 16 - (cropLeft + cropRight) * cropUnitX);
    outputHeight = static_cast<int>((heightInMapUnitsMinus1 + 1) * 16 * (isFrameMbsOnly ? 1 : 2) -
                                    (cropTop + cropBottom) * cropUnitY);
    return outputWidth > 0 && outputHeight > 0;
}
