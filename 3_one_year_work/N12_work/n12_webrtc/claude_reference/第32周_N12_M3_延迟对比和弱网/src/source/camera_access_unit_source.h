// 摄像头 → MPP H.264 编码 → 一帧一个 AccessUnit。readNextAccessUnit 在一个线程里调（采集和编码都在这个线程）；
// requestKeyFrame 可以在任何线程调（PLI 回调在 libdatachannel 的线程里），只置一个原子标志
#pragma once

#include <atomic>
#include <string>

#include "camera/camera_capture.h"
#include "encoder/mpp_encoder.h"
#include "source/access_unit_source.h"

struct CameraSourceConfig {
    std::string devicePath = "/dev/video22"; // ISP0 mainpath（Day 3 用 CameraFinder 找到的）
    int captureWidth = 1920;
    int captureHeight = 1080;
    int fps = 30;
    int bps = 4 * 1000 * 1000;
    int gop = 60;
    int h264Profile = 100;
    int rotation = 3;          // 摄像头侧装，Day 3/4 用 270°
    int skipFrameCount = 30;   // 开头丢掉的帧：自动曝光、白平衡还没稳定
};

class CameraAccessUnitSource : public AccessUnitSource {
public:
    bool open(const CameraSourceConfig &requestedConfig);

    VideoCodec getCodec() const override { return VideoCodec::H264; }
    const ParameterSets &getParameterSets() const override { return parameterSets; }
    bool isLiveSource() const override { return true; }
    SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) override;
    void requestKeyFrame() override { isKeyFrameRequested.store(true); }

    int64_t getRequestedIdrCount() const { return requestedIdrCount; }

private:
    CameraCapture camera;
    MppEncoder encoder;
    ParameterSets parameterSets;
    std::atomic<bool> isKeyFrameRequested{false};
    int64_t requestedIdrCount = 0;
};
