//
// Created by DEV on 2026/11/26.
//

#include "app/m3_encode_mosaic.h"

#include "app/app_config.h"
#include "app/channel_helpers.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_channel.h"
#include "pipeline/encode/encode_stage.h"
#include "pipeline/mosaic_compose_stage.h"
#include <memory>
#include <thread>
#include <vector>

static bool runComposeEncodeLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    MosaicComposeStage& composeStage, EncodeStage& encodeStage) {
    while (true) {
        auto composeResult = composeStage.composeNextMosaic(channelPtrs);
        if (composeResult == ComposeResult::AllChannelsEnded) {
            return encodeStage.drainEncoder();
        }
        if (composeResult != ComposeResult::Mosaic) {
            abortAllChannel(channelPtrs);
            return false;
        }
        if (!encodeStage.encodePicture(composeStage.getMosaicPicture())) {
            abortAllChannel(channelPtrs);
            return false;
        }
    }
}

/**
 * @brief 4路解码---->拼图---->编码
 * @param outputPath
 * @param tag
 * @return
 */
int runMosaicEncodePipeline(const char* outputPath, const char* tag) {
    // step 1: 打开4路通道
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openAllChannel(channelPtrs)) {
        return 1;
    }
    // step 2: 打开拼图段
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        return 1;
    }
    // step 3: 打开编码段。编码器的stride必须和大图buffer的实际排布一样（1920x1088），直接从大图取
    const Nv12Picture& mosaicPicture = composeStage.getMosaicPicture();
    EncoderConfig encoderConfig;
    encoderConfig.width      = mosaicPicture.width;
    encoderConfig.height     = mosaicPicture.height;
    encoderConfig.horStride  = mosaicPicture.horStride;
    encoderConfig.verStride  = mosaicPicture.verStride;
    encoderConfig.codingType = MPP_VIDEO_CodingHEVC;
    encoderConfig.rcMode     = MPP_ENC_RC_MODE_CBR;
    encoderConfig.bps        = kMosaicBps;
    encoderConfig.fps        = kMosaicFps;
    encoderConfig.gop        = kMosaicGop;
    EncodeStage encodeStage;
    if (!encodeStage.open(encoderConfig, outputPath)) {
        return 1;
    }
    // step 4: 每路起一个解码线程
    const double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& decodeChannel : channelPtrs) {
        DecodeChannel& decodeChannelRef = *decodeChannel;
        decodeThreads.emplace_back([&decodeChannelRef] { decodeChannelRef.runDecodeLoop(); });
    }
    // step 5:主线程拼图，编码
    const bool isComposeEncodeOk = runComposeEncodeLoop(channelPtrs, composeStage, encodeStage);
    // step 6:等解码线程结束
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;
    // 第 7 步 打印结果
    const bool isChannelsOk = printAllChannelResult(channelPtrs, composeStage, tag);
    const int encodedFrameCount = encodeStage.getEncodedFrameCount();
    LOGI(tag, "拼了 %d 张大图，编码 %d 帧，用时 %.0f ms，%.1f fps", composeStage.getComposedMosaicCount(),
         encodedFrameCount, elapsedMs, elapsedMs > 0 ? encodedFrameCount * 1000.0 / elapsedMs : 0.0);
    LOGI(tag, "输出 %lld 字节（%s）", static_cast<long long>(encodeStage.getWrittenBytes()), outputPath);
    if (!isComposeEncodeOk || !isChannelsOk) {
        LOGE(tag, "失败：拼图编码%s，通道%s", isComposeEncodeOk ? "正常" : "出错", isChannelsOk ? "正常" : "不正常");
        return 1;
    }
    return 0;
}

int runM3EncodeMosaic() {
    return runMosaicEncodePipeline(kM3OutputPath, "M3");
}
