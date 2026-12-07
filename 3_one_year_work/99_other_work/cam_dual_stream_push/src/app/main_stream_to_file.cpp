// 流程照 N13 的 app/m2_capture_encode.cpp，改动：rotation 用 kRotation；第一帧核对采集时间戳是不是单调时钟
#include "app/main_stream_to_file.h"

#include <cstdio>
#include <vector>

#include "app/app_config.h"
#include "camera/camera_capture.h"
#include "common/file_ptr.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "encoder/mpp_encoder.h"

static const char *kTag = "MainToFile";

int runMainStreamToFile(int frameCount, const std::string &outputPath) {
    LOGI(kTag, "===== 主码流写文件：%s → %s，%d 帧 =====", kCameraDevicePath, outputPath.c_str(), frameCount);
    // 第 1 步 开摄像头：宽高、stride 以驱动 G_FMT 回来的为准
    CameraCapture camera;
    if (!camera.openAndStart(kCameraDevicePath, kCameraWidth, kCameraHeight)) {
        LOGE(kTag, "打不开摄像头。如果上面是 Device or resource busy，就是被别的进程占着（GStreamer？先 pkill gst-launch）");
        return 1;
    }

    // 第 2 步 编码器：width / height / stride 填摄像头给的（旋转前），旋转交给编码器
    EncoderConfig encoderConfig;
    encoderConfig.width = camera.getWidth();
    encoderConfig.height = camera.getHeight();
    encoderConfig.horStride = camera.getHorStride();
    encoderConfig.verStride = camera.getVerStride();
    encoderConfig.bps = kMainBps;
    encoderConfig.fps = kFps;
    encoderConfig.gop = kGop;
    encoderConfig.rotation = kRotation;
    MppEncoder encoder;
    if (!encoder.init(encoderConfig)) {
        return 1;
    }
    FilePtr outputFilePtr(std::fopen(outputPath.c_str(), "wb"));
    if (!outputFilePtr) {
        LOGE(kTag, "打不开 %s", outputPath.c_str());
        return 1;
    }

    // 第 3 步 采集 → 编码 → 写文件
    int encodedFrameCount = 0;
    for (int frameIndex = 0; frameIndex < kSkipFrameCount + frameCount && !isStopRequested(); ++frameIndex) {
        int64_t captureTimeUs = 0;
        const int filledBufIndex = camera.dequeueFilledBuffer(captureTimeUs);
        if (filledBufIndex < 0) {
            return 1;
        }
        if (frameIndex == 0) {
            // steady_clock 在 Linux 上就是 CLOCK_MONOTONIC：两者的差只有采集到 DQBUF 的几十毫秒，
            // 说明采集时间戳也是单调时钟；差出几十年就是墙上时间
            LOGI(kTag, "第一帧：DQBUF 时刻 - 采集时间戳 = %lld us", static_cast<long long>(getSteadyTimeUs() - captureTimeUs));
        }
        EncodedPacket encodedPacket;
        const bool shouldEncode = frameIndex >= kSkipFrameCount;
        const bool isEncoded = !shouldEncode || encoder.encode(camera.getMppBuffer(filledBufIndex), encodedPacket);
        // 编码是同步的：encode 返回时编码器已经读完这块 buffer，可以还给摄像头
        if (!camera.queueBuffer(filledBufIndex) || !isEncoded) {
            return 1;
        }
        if (!encodedPacket.data.empty()) {
            if (std::fwrite(encodedPacket.data.data(), 1, encodedPacket.data.size(), outputFilePtr.get()) !=
                encodedPacket.data.size()) {
                LOGE(kTag, "写 %s 没写完（磁盘满了？）", outputPath.c_str());
                return 1;
            }
            ++encodedFrameCount;
        }
    }
    LOGI(kTag, "%d 帧写进 %s", encodedFrameCount, outputPath.c_str());
    return encodedFrameCount == frameCount ? 0 : 1;
}
