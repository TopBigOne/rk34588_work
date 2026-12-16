#include "media/nal_unit.h"

// 3 个函数的说明和 NAL 头位布局见 nal_unit.h
int getNalType(VideoCodec codec, const uint8_t *nalHeader) {
    if (codec == VideoCodec::H264) {
        return nalHeader[0] & 0x1F; // 低 5 位
    }
    return (nalHeader[0] >> 1) & 0x3F; // 第 1～6 位（最高位是 forbidden_zero_bit）
}

bool isVclNal(VideoCodec codec, int nalType) {
    if (codec == VideoCodec::H264) {
        return nalType >= 1 && nalType <= 5;
    }
    return nalType >= 0 && nalType <= 31;
}

bool isKeyFrameNal(VideoCodec codec, int nalType) {
    if (codec == VideoCodec::H264) {
        return nalType == 5;
    }
    return nalType >= 16 && nalType <= 21;
}
