#include "source/camera_access_unit_source.h"

#include <vector>

#include "common/log.h"
#include "common/time_utils.h"
#include "media/annexb_nal_splitter.h"

static const char *const kTag = "CameraSource";

bool CameraAccessUnitSource::open(const char *devicePath, const EncoderConfig &requestedConfig) {
    // 第 1 步 摄像头开始采集
    if (!camera.openAndStart(devicePath, requestedConfig.width, requestedConfig.height)) {
        return false;
    }
    // 第 2 步 编码器：宽高、stride 用摄像头实际给的，否则编码器按错误的排布读像素
    EncoderConfig encoderConfig = requestedConfig;
    encoderConfig.width = camera.getWidth();
    encoderConfig.height = camera.getHeight();
    encoderConfig.horStride = camera.getHorStride();
    encoderConfig.verStride = camera.getVerStride();
    if (!encoder.init(encoderConfig)) {
        return false;
    }
    codec = encoderConfig.codingType == MPP_VIDEO_CodingHEVC ? VideoCodec::H265 : VideoCodec::H264;

    // 第 3 步 码流头（SPS/PPS，H.265 还有 VPS）→ 参数集，DESCRIBE 用。
    // 编码器设了 EACH_IDR，每个 IDR 前也会带一份，所以这份头不用再发给客户端
    std::vector<uint8_t> headerBytes;
    if (!encoder.getHeader(headerBytes) ||
        !findParameterSets(codec, headerBytes.data(), headerBytes.size(), parameterSets)) {
        LOGE(kTag, "取不到码流头里的参数集");
        return false;
    }
    LOGI(kTag, "%s → %s %dx%d %d fps，GOP %d，码率 %d kbps", devicePath, getVideoCodecName(codec),
         encoderConfig.width, encoderConfig.height, encoderConfig.fps, encoderConfig.gop, encoderConfig.bps / 1000);
    return true;
}

VideoCodec CameraAccessUnitSource::getCodec() const {
    return codec;
}

const ParameterSets &CameraAccessUnitSource::getParameterSets() const {
    return parameterSets;
}

bool CameraAccessUnitSource::isLiveSource() const {
    return true;
}

void CameraAccessUnitSource::requestKeyFrame() {
    encoder.requestKeyFrame();
}

SourceReadResult CameraAccessUnitSource::readNextAccessUnit(AccessUnit &outputUnit) {
    // TODO(手敲 第 6 步) 取一块 buffer → 记采集时刻 → 编码 → 还 buffer → 切 NAL 装进 outputUnit：
    //   见 doc/02_M3手敲流程.md 第 6 步
    (void)outputUnit; // 占位：敲完删掉这一行和下一行
    return SourceReadResult::Error;
}
