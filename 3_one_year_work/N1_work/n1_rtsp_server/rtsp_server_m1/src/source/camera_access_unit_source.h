#pragma once

#include "camera/camera_capture.h"
#include "encoder/mpp_encoder.h"
#include "source/access_unit_source.h"

/**
 * 摄像头源：V4L2 采集一帧 → MPP 编码（dma-buf 零拷贝）→ 编出来的包切成 NAL → 一帧。
 * MPP 一次 encode 交出的就是完整一帧，所以不用 groupNalsIntoAccessUnits 猜帧边界。
 */
class CameraAccessUnitSource : public AccessUnitSource {
public:
    /**
     * @brief 打开摄像头、初始化编码器、取码流头里的参数集
     * @param[in] devicePath      摄像头节点，例如 "/dev/video22"
     * @param[in] requestedConfig 编码参数；width、height 是想要的采集尺寸，horStride、verStride 会换成摄像头实际的
     * @return true = 成功
     */
    bool open(const char *devicePath, const EncoderConfig &requestedConfig);

    VideoCodec getCodec() const override;
    const ParameterSets &getParameterSets() const override;
    bool isLiveSource() const override;
    SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) override;
    void requestKeyFrame() override;

private:
    CameraCapture camera;
    MppEncoder encoder;
    VideoCodec codec = VideoCodec::H264;
    ParameterSets parameterSets;
};
