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
    LOGI(kTag, "%s → %s %dx%d %d fps，GOP %d，码率 %d kbps", devicePath, getVideoCodecName(codec), encoderConfig.width,
         encoderConfig.height, encoderConfig.fps, encoderConfig.gop, encoderConfig.bps / 1000);
    return true;
}

VideoCodec CameraAccessUnitSource::getCodec() const { return codec; }

const ParameterSets &CameraAccessUnitSource::getParameterSets() const { return parameterSets; }

bool CameraAccessUnitSource::isLiveSource() const { return true; }

void CameraAccessUnitSource::requestKeyFrame() { encoder.requestKeyFrame(); }

/**
 * @brief 读下一帧
 * @param[out] outputUnit 一帧
 * @return Ok / EndOfStream（文件读完且不循环）/ Error
 * @note 摄像头源会阻塞到下一帧编完
 */
SourceReadResult CameraAccessUnitSource::readNextAccessUnit(AccessUnit &outputUnit) {
    // step 1:
    auto filledBufferIndex = camera.dequeueFilledBuffer();
    if (filledBufferIndex < 0) {
        return SourceReadResult::Error;
    }
    const int64_t captureTimeUs = getNowUs();
    // step 2:
    EncodedPacket encodedPacket;
    bool isEncoded = encoder.encode(camera.getMppBuffer(filledBufferIndex), encodedPacket, false);
    // todo 这是把bufferIndex 还回去吗
    camera.queueBuffer(filledBufferIndex);
    if (!isEncoded) {
        return SourceReadResult::Error;
    }
    // step 3： 一个包等于一帧，切成NAL
    std::vector<NalView> nals;
    splitAnnexBNals(encodedPacket.data.data(), encodedPacket.data.size(), nals);
    outputUnit = AccessUnit{};
    for (const NalView &nalView: nals) {
        outputUnit.nalUnits.emplace_back(nalView.data, nalView.data + nalView.sizeBytes);
    }

    outputUnit.isKeyFrame = encodedPacket.isKeyFrame;
    outputUnit.captureTimeUs = captureTimeUs;

    return SourceReadResult::Ok;
}
