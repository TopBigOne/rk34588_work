// 双码流推流主循环。每帧的顺序照 Day 4 M3（app/m3_dual_stream_from_camera.cpp）：
// DQBUF → 编主码流 → RGA 缩放 → QBUF（摄像头 buffer 已经没人读了，先还回去）→ 编子码流 → 两路推流
#include "app/dual_stream_push.h"

#include <vector>

#include "app/app_config.h"
#include "camera/camera_capture.h"
#include "common/log.h"
#include "common/mpp_utils.h"
#include "common/nv12_picture.h"
#include "common/stop_signal.h"
#include "encoder/mpp_encoder.h"
#include "rga/rga_resizer.h"
#include "stream/rtsp_pusher.h"

static const char *kTag = "DualPush";

/**
 * @brief 初始化编码器，取出它的 SPS/PPS，用它打开一路 RTSP 推流
 * @param[in]  encoderConfig  编码参数（width / height 是旋转前的）
 * @param[in]  url            推流地址
 * @param[out] encoder        要初始化的编码器
 * @param[out] pusher         要打开的推流器
 * @return true = 编码器和推流都准备好了；false = 某一步失败（已打印原因）
 * @note 推流器的宽高按编码器的输出填：rotation 是 90° / 270° 时宽高对调
 */
static bool openEncoderAndPusher(const EncoderConfig &encoderConfig, const char *url, MppEncoder &encoder,
                                 RtspPusher &pusher) {
    if (!encoder.init(encoderConfig)) {
        return false;
    }
    std::vector<uint8_t> spsPpsAnnexB;
    if (!encoder.getHeader(spsPpsAnnexB)) {
        LOGE(kTag, "取 SPS/PPS 失败");
        return false;
    }
    const bool isRotatedSideways = encoderConfig.rotation == MPP_ENC_ROT_90 || encoderConfig.rotation == MPP_ENC_ROT_270;
    const int outputWidth = isRotatedSideways ? encoderConfig.height : encoderConfig.width;
    const int outputHeight = isRotatedSideways ? encoderConfig.width : encoderConfig.height;
    return pusher.open(url, outputWidth, outputHeight, spsPpsAnnexB);
}

/**
 * @brief 按两路共用的参数（码率以外）填一份编码配置
 * @param[in] picture  编码器的输入画面：宽高、stride 都从这里取（旋转前的）
 * @param[in] bps      目标码率，单位 bit/s
 * @return 编码配置
 */
static EncoderConfig makeEncoderConfig(const Nv12Picture &picture, int bps) {
    EncoderConfig encoderConfig;
    encoderConfig.width = picture.width;
    encoderConfig.height = picture.height;
    encoderConfig.horStride = picture.horStride;
    encoderConfig.verStride = picture.verStride;
    encoderConfig.bps = bps;
    encoderConfig.fps = kFps;
    encoderConfig.gop = kGop;
    encoderConfig.rotation = kRotation;
    return encoderConfig;
}

int runDualStreamPush() {
    LOGI(kTag, "===== %s → 主码流 %s + 子码流 %s =====", kCameraDevicePath, kMainUrl, kSubUrl);
    // ⚠️ 声明顺序就是析构的反序：推流器最先析构（发 TEARDOWN），再关编码器，再还子码流 buffer、释放 group，最后停摄像头
    CameraCapture camera;
    MppBufferGroupPtr bufferGroupPtr; // 子码流 buffer 从这里申请
    MppBufferPtr subBufferPtr;        // 管子码流 buffer 的释放（RGA 的输出、子码流编码器的输入）
    MppEncoder mainEncoder;
    MppEncoder subEncoder;
    RtspPusher mainPusher;
    RtspPusher subPusher;

    // 第 1 步 开摄像头：宽高、stride 以驱动 G_FMT 回来的为准
    if (!camera.openAndStart(kCameraDevicePath, kCameraWidth, kCameraHeight)) {
        LOGE(kTag, "打不开摄像头。如果上面是 Device or resource busy，就是被别的进程占着（GStreamer？先 pkill gst-launch）");
        return 1;
    }
    // 摄像头画面的描述：mppBuf 每帧换成 DQBUF 拿到的那块，宽高、stride 不变
    Nv12Picture cameraPicture = {.mppBuf = nullptr,
                                 .width = camera.getWidth(),
                                 .height = camera.getHeight(),
                                 .horStride = camera.getHorStride(),
                                 .verStride = camera.getVerStride()};

    // 第 2 步 子码流 buffer：DRM 类型的 group，申请出来的 buffer 有 dma-buf fd，RGA 写、编码器读都靠这个 fd（零拷贝）。
    // CACHABLE：CPU 访问时走 cache；这里只有 RGA 和编码器两个硬件读写，CPU 不碰像素
    MppBufferGroup rawGroup = nullptr;
    if (mpp_buffer_group_get_internal(&rawGroup, static_cast<MppBufferType>(MPP_BUFFER_TYPE_DRM | MPP_BUFFER_FLAGS_CACHABLE)) !=
        MPP_OK) {
        LOGE(kTag, "mpp_buffer_group_get_internal 失败");
        return 1;
    }
    bufferGroupPtr.reset(rawGroup);
    Nv12Picture subPicture = makeAlignedNv12Picture(kSubWidth, kSubHeight); // 640×360，stride 640×368
    subBufferPtr = allocNv12Buffer(bufferGroupPtr.get(), subPicture);
    if (!subBufferPtr) {
        return 1;
    }

    // 第 3 步 两个编码器 + 两路推流。编码器输入填旋转前的宽高、stride，旋转交给编码器
    if (!openEncoderAndPusher(makeEncoderConfig(cameraPicture, kMainBps), kMainUrl, mainEncoder, mainPusher) ||
        !openEncoderAndPusher(makeEncoderConfig(subPicture, kSubBps), kSubUrl, subEncoder, subPusher)) {
        return 1;
    }

    // 第 4 步 主循环，直到 Ctrl+C
    EncodedPacket mainPacket; // 每帧复用，避免每帧重新分配 vector
    EncodedPacket subPacket;
    int64_t firstCaptureTimeUs = -1;
    int pushedFrameCount = 0;
    for (int frameIndex = 0; !isStopRequested(); ++frameIndex) {
        // ① 取一帧
        int64_t captureTimeUs = 0;
        const int filledBufIndex = camera.dequeueFilledBuffer(captureTimeUs);
        if (filledBufIndex < 0) {
            return 1;
        }
        if (frameIndex < kSkipFrameCount) {
            if (!camera.queueBuffer(filledBufIndex)) {
                return 1;
            }
            continue;
        }
        // pts：从第一帧算起经过的时间，两路用同一个值，播放端能按它对齐主、子码流。
        // 采集时间戳是单调时钟（2026-12-07 实测和 steady_clock 只差 322 us），用它而不是"帧序号 × 3000"：
        // 丢帧时 pts 跟着真实时间走，播放端不会越播越快
        if (firstCaptureTimeUs < 0) {
            firstCaptureTimeUs = captureTimeUs;
        }
        // 微秒 → 1/90000 秒：× 90000 / 1000000 = × 9 / 100
        const int64_t ptsIn90kHz = (captureTimeUs - firstCaptureTimeUs) * 9 / 100;

        // ② 主码流编码器、RGA 都直接读摄像头的 buffer（dma-buf，零拷贝）。两个调用都是同步的
        cameraPicture.mppBuf = camera.getMppBuffer(filledBufIndex);
        const bool isMainEncoded = mainEncoder.encode(cameraPicture.mppBuf, mainPacket);
        const bool isResized = isMainEncoded && resizeNv12ByRga(cameraPicture, subPicture);
        // ③ 编码器和 RGA 都读完了，摄像头 buffer 马上还给驱动，让它早点开始写下一帧
        if (!camera.queueBuffer(filledBufIndex) || !isResized) {
            return 1;
        }
        // ④ 子码流编码器读 RGA 刚缩好的 buffer，不再碰摄像头的 buffer
        if (!subEncoder.encode(subPicture.mppBuf, subPacket)) {
            return 1;
        }
        // ⑤ 两路推流，同一个 pts
        if (!mainPusher.writeFrame(mainPacket, ptsIn90kHz) || !subPusher.writeFrame(subPacket, ptsIn90kHz)) {
            return 1;
        }
        ++pushedFrameCount;
        if (pushedFrameCount % kStatsIntervalFrames == 0) {
            LOGI(kTag, "已推 %d 帧：主码流 %lld 字节，子码流 %lld 字节", pushedFrameCount,
                 static_cast<long long>(mainPusher.getWrittenBytes()), static_cast<long long>(subPusher.getWrittenBytes()));
        }
    }
    LOGI(kTag, "收到退出信号，共推 %d 帧，开始收尾", pushedFrameCount);
    const bool isMainClosed = mainPusher.close();
    const bool isSubClosed = subPusher.close();
    return isMainClosed && isSubClosed ? 0 : 1;
}
