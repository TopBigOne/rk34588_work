#include "app/m2_capture_encode.h"

#include <cstdio>

#include "camera/camera_capture.h"
#include "common/file_ptr.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "encoder/mpp_encoder.h"

static const char *kTag = "Capture";
static constexpr int kSkipFrameCount = 10; // 开头丢几帧：缓冲区里可能还是上一次采集留下的旧画面（推断）

int runM2CaptureEncode(const std::string &videoPath, int frameCount, const std::string &outputPath, int requestedWidth,
                       int requestedHeight) {
    LOGI(kTag, "===== 采集 %s → H.264 %s（%d 帧，要 %dx%d）=====", videoPath.c_str(), outputPath.c_str(), frameCount,
         requestedWidth, requestedHeight);
    // 第 1 步 开摄像头。驱动可能把分辨率改成它支持的值：以 G_FMT 回来的为准
    CameraCapture camera;
    if (!camera.openAndStart(videoPath.c_str(), requestedWidth, requestedHeight)) {
        LOGE(kTag, "打不开或格式不对：是 ISP 的 mainpath 吗？（scripts/find_video_node.sh 查）");
        return 1;
    }
    if (camera.getWidth() != requestedWidth || camera.getHeight() != requestedHeight) {
        LOGW(kTag, "驱动把分辨率从 %dx%d 改成了 %dx%d", requestedWidth, requestedHeight, camera.getWidth(),
             camera.getHeight());
    }

    // 第 2 步 编码器：宽高、stride 全用摄像头给的（不旋转，画面方向和 sensor 一致）
    EncoderConfig encoderConfig;
    encoderConfig.width = camera.getWidth();
    encoderConfig.height = camera.getHeight();
    encoderConfig.horStride = camera.getHorStride();
    encoderConfig.verStride = camera.getVerStride();
    encoderConfig.rotation = 0;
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
    size_t outputBytes = 0;
    const int64_t startUs = getSteadyTimeUs();
    for (int frameIndex = 0; frameIndex < kSkipFrameCount + frameCount && !isStopRequested(); ++frameIndex) {
        const int filledBufIndex = camera.dequeueFilledBuffer();
        if (filledBufIndex < 0) {
            return 1;
        }
        EncodedPacket encodedPacket;
        const bool shouldEncode = frameIndex >= kSkipFrameCount;
        const bool isEncoded = !shouldEncode || encoder.encode(camera.getMppBuffer(filledBufIndex), encodedPacket);
        // 编码是同步的：返回时编码器已经读完这块 buffer，可以还给摄像头
        if (!camera.queueBuffer(filledBufIndex) || !isEncoded) {
            return 1;
        }
        if (shouldEncode && !encodedPacket.data.empty()) {
            std::fwrite(encodedPacket.data.data(), 1, encodedPacket.data.size(), outputFilePtr.get());
            outputBytes += encodedPacket.data.size();
            ++encodedFrameCount;
        }
    }
    const double elapsedSeconds = static_cast<double>(getSteadyTimeUs() - startUs) / 1e6;
    LOGI(kTag, "%d 帧，%zu 字节，用时 %.2f 秒（含开头丢掉的 %d 帧），约 %.1f fps", encodedFrameCount, outputBytes,
         elapsedSeconds, kSkipFrameCount, (encodedFrameCount + kSkipFrameCount) / elapsedSeconds);
    return encodedFrameCount == frameCount ? 0 : 1;
}
