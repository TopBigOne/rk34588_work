#include "source/camera_access_unit_source.h"

#include "common/log.h"
#include "common/time_utils.h"
#include "source/h264_nal_utils.h"

static const char *kTag = "CameraSource";

bool CameraAccessUnitSource::open(const CameraSourceConfig &requestedConfig) {
    if (!camera.openAndStart(requestedConfig.devicePath.c_str(), requestedConfig.captureWidth,
                             requestedConfig.captureHeight)) {
        return false;
    }
    // stride 用驱动给的：verStride 填 0 的话编码器按 16 对齐算成 1088，UV 平面就找错了
    EncoderConfig encoderConfig;
    encoderConfig.width = camera.getWidth();
    encoderConfig.height = camera.getHeight();
    encoderConfig.horStride = camera.getHorStride();
    encoderConfig.verStride = camera.getVerStride();
    encoderConfig.fps = requestedConfig.fps;
    encoderConfig.bps = requestedConfig.bps;
    encoderConfig.gop = requestedConfig.gop;
    encoderConfig.h264Profile = requestedConfig.h264Profile;
    encoderConfig.rotation = requestedConfig.rotation;
    if (!encoder.init(encoderConfig)) {
        return false;
    }
    std::vector<uint8_t> header;
    if (!encoder.getHeader(header)) {
        return false;
    }
    for (const NalUnitView &nalView : splitAnnexBNalUnits(header.data(), header.size())) {
        const int nalType = getH264NalType(nalView.data);
        if (nalType == h264_nal_type::kSps) {
            parameterSets.sps.assign(nalView.data, nalView.data + nalView.sizeBytes);
        } else if (nalType == h264_nal_type::kPps) {
            parameterSets.pps.assign(nalView.data, nalView.data + nalView.sizeBytes);
        }
    }
    if (parameterSets.sps.size() < 4 || parameterSets.pps.empty()) {
        LOGE(kTag, "编码器没给出 SPS/PPS");
        return false;
    }
    for (int frameIndex = 0; frameIndex < requestedConfig.skipFrameCount; ++frameIndex) {
        const int filledBufIndex = camera.dequeueFilledBuffer();
        if (filledBufIndex < 0 || !camera.queueBuffer(filledBufIndex)) {
            return false;
        }
    }
    LOGI(kTag, "SPS %zu 字节（profile_idc %d，level_idc %d），PPS %zu 字节", parameterSets.sps.size(),
         parameterSets.sps[1], parameterSets.sps[3], parameterSets.pps.size());
    return true;
}

SourceReadResult CameraAccessUnitSource::readNextAccessUnit(AccessUnit &outputUnit) {
    // 第 1 步 取一块摄像头写好的 buffer（阻塞，30 fps 时最多约 33 ms）
    const int filledBufIndex = camera.dequeueFilledBuffer();
    if (filledBufIndex < 0) {
        return SourceReadResult::Error;
    }
    const int64_t captureTimeUs = getSteadyTimeUs();

    // 第 2 步 有人要关键帧：在编这一帧之前告诉编码器（control 和 encode 在同一个线程，不用加锁）
    if (isKeyFrameRequested.exchange(false)) {
        encoder.requestIdrFrame();
        ++requestedIdrCount;
    }

    // 第 3 步 编码（同步：返回时编码器已经读完这块 buffer）→ 还给摄像头
    EncodedPacket encodedPacket;
    const bool isEncoded = encoder.encode(camera.getMppBuffer(filledBufIndex), encodedPacket);
    const bool isQueued = camera.queueBuffer(filledBufIndex);
    if (!isEncoded || !isQueued) {
        return SourceReadResult::Error;
    }

    // 第 4 步 Annex-B → 一个个 NAL（不带起始码）
    outputUnit = AccessUnit();
    outputUnit.captureTimeUs = captureTimeUs;
    outputUnit.isKeyFrame = encodedPacket.isKeyFrame;
    for (const NalUnitView &nalView : splitAnnexBNalUnits(encodedPacket.data.data(), encodedPacket.data.size())) {
        outputUnit.nalUnits.emplace_back(nalView.data, nalView.data + nalView.sizeBytes);
    }
    return SourceReadResult::Ok;
}
