//
// Created by DEV on 2026/12/8.
//


#include "app/m5_mosaic_by_clock.h"

#include "app/app_config.h"
#include "app/channel_helpers.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_stage.h"
#include "pipeline/encode/encode_stage.h"
#include "pipeline/mosaic_compose_stage.h"
#include "sync/master_clock.h"
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

/**
 *  按照：kM5ChannelInputs 建好4路通道：打开文件，初始化解码器，设置打时间戳的帧率和人为停顿
 * @param channelPtrs
 * @return
 */
static bool openChannelsWithTimestamps(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (int i = 0; i < kChannelCount; ++i) {
        auto channelInput = kM5ChannelInputs[i];
        channelPtrs.push_back(std::make_unique<DecodeChannel>(i, kFrameQueueCapacity));
        DecodeChannel& channel = *channelPtrs.back();
        if (!channel.open(channelInput.streamPath, channelInput.codingType)) {
            return false;
        }
        channel.setPtsFrameRate(channelInput.framePerSecond);
        channel.setDecodeStall(channelInput.stallAtFrameIndex, channelInput.stallDurationMs);
    }
    return true;
}

/**
 *  按主时钟对齐拼图,编码;
 *  第一张阻塞着拼图（等4路都有第一帧），然后开始计时，每1/30 秒拼一张
 * @param channelPtrs
 * @param composeStage
 * @param encodeStage
 * @return
 */
static bool runComposeByClockEncodeLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    MosaicComposeStage& composeStage, EncodeStage& encodeStage) {
    // step 1:
    auto composeMosaicResult = composeStage.composeNextMosaic(channelPtrs);
    if (composeMosaicResult != ComposeResult::Mosaic) {
        abortAllChannel(channelPtrs);
        return false;
    }
    if (!encodeStage.encodePicture(composeStage.getMosaicPicture())) {
        abortAllChannel(channelPtrs);
        return false;
    }
    // step 2:
    MasterClock masterClock;
    masterClock.start();
    // step 3:
    for (int64_t mosaicIndex = 1;; ++mosaicIndex) {
        masterClock.sleepUntilPositionUs(mosaicIndex * 1000000 / kM5MosaicFps);
        composeMosaicResult = composeStage.composeMosaicByClock(channelPtrs, masterClock.getPositionUs());
        if (composeMosaicResult == ComposeResult::AllChannelsEnded) {
            return encodeStage.drainEncoder();
        }
        if (composeMosaicResult != ComposeResult::Mosaic) {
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
 *
 * * 4路不同帧率--> 按主时钟对齐拼图-->编码
 * @param outputPath
 * @param tag
 * @return
 */
int runAlignedMosaicPipeline(const char* outputPath, const char* tag) {
    // step 1:
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openChannelsWithTimestamps(channelPtrs)) {
        return 1;
    }
    // step 2:
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        return 1;
    }
    auto mosaicPicture = composeStage.getMosaicPicture();
    EncoderConfig encoderConfig;
    encoderConfig.width      = mosaicPicture.width;
    encoderConfig.height     = mosaicPicture.height;
    encoderConfig.horStride  = mosaicPicture.horStride;
    encoderConfig.verStride  = mosaicPicture.verStride;
    encoderConfig.codingType = MPP_VIDEO_CodingHEVC;
    encoderConfig.rcMode     = MPP_ENC_RC_MODE_CBR;
    encoderConfig.bps        = kMosaicBps;
    encoderConfig.fps        = kM5MosaicFps;
    encoderConfig.gop        = kMosaicGop;

    // step 3:
    EncodeStage encodeStage;
    if (!encodeStage.open(encoderConfig, outputPath)) {
        return 1;
    }
    // step 4:
    const double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        DecodeChannel& channel = *channelPtr;
        decodeThreads.emplace_back([&channel] { channel.runDecodeLoop(); });
    }

    // step 5:
    const bool isComposeEncodeOk = runComposeByClockEncodeLoop(channelPtrs, composeStage, encodeStage);
    // step 6:
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;
    // 第 7 步 打印每一路的结果
    bool isChannelsOk = true;
    for (const std::unique_ptr<DecodeChannel> &channelPtr : channelPtrs) {
        const int channelIndex = channelPtr->getChannelIndex();
        const DecodeStage &decodeStage = channelPtr->getDecodeStage();
        LOGI(tag, "ch%d %d fps：解出 %d 帧（错误 %d），显示 %d，重复 %d，丢弃 %d", channelIndex,
             kM5ChannelInputs[channelIndex].framePerSecond, decodeStage.getDecodedFrameCount(),
             decodeStage.getErrorFrameCount(), composeStage.getDrawnFrameCount(channelIndex),
             composeStage.getRepeatedFrameCount(channelIndex), composeStage.getDroppedFrameCount(channelIndex));
        if (!channelPtr->isDecodeLoopOk() || decodeStage.getErrorFrameCount() > 0) {
            isChannelsOk = false;
        }
    }
    LOGI(tag, "拼了 %d 张大图，编码 %d 帧，用时 %.0f ms（实时速度，预期约 60000 ms）", composeStage.getComposedMosaicCount(),
         encodeStage.getEncodedFrameCount(), elapsedMs);
    LOGI(tag, "输出 %lld 字节（%s）", static_cast<long long>(encodeStage.getWrittenBytes()), outputPath);
    if (!isComposeEncodeOk || !isChannelsOk) {
        LOGE(tag, "失败：拼图编码%s，通道%s", isComposeEncodeOk ? "正常" : "出错", isChannelsOk ? "正常" : "不正常");
        return 1;
    }
    return 0;
}
/**
 * @brief M5：输出到文件
 * @return 0 = 成功；1 = 失败
 * @note 无
 */
int runM5AlignedMosaic() {
    return runAlignedMosaicPipeline(kM5OutputPath, "M5");
}

/**
 * @brief M5 上屏：输出到 FIFO
 * @return 0 = 成功；1 = 失败
 * @note 必须先有 gst 打开 FIFO 的读端，用 run_m4_on_board_with_mac.sh m5screen 运行
 */
int runM5AlignedMosaicOnScreen() {
    return runAlignedMosaicPipeline(kM4FifoPath, "M5screen");
}

