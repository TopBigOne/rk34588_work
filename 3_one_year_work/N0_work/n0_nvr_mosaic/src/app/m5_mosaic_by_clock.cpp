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
 * @brief 按 kM5ChannelInputs 建好 4 路通道：打开文件、创建解码器，设置打时间戳的帧率和人为停顿
 * @param[out] channelPtrs  建好的通道追加到这里
 * @return true = 4 路都打开了；false = 某一路打开失败（已打印原因）
 * @note 和 openAllChannels 的区别：输入表不同，多了 setPtsFrameRate、setDecodeStall。都要在起解码线程之前设置
 */
static bool openChannelsWithTimestamps(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        const TimedChannelInput& channelInput = kM5ChannelInputs[channelIndex];
        channelPtrs.push_back(std::make_unique<DecodeChannel>(channelIndex, kFrameQueueCapacity));
        DecodeChannel& channel = *channelPtrs.back();
        if (!channel.open(channelInput.streamPath, channelInput.codingType)) {
            return false;
        }
        channel.setPtsFrameRate(channelInput.fps);
        channel.setDecodeStall(channelInput.stallAtFrameIndex, channelInput.stallDurationMs);
    }
    return true;
}

/**
 * @brief 按主时钟拼图编码的循环
 * @param[in,out] channelPtrs   各路通道（解码线程已经在跑）
 * @param[in,out] composeStage  拼图段
 * @param[in,out] encodeStage   编码段
 * @return true = 正常结束；false = 拼图或编码出错（已经叫停所有通道）
 * @note 第 1 步 第一张阻塞着拼（composeNextMosaic，等 4 路都有第一帧）；第 2 步 主时钟从这时开始计时；
 *       第 3 步 第 k 拍睡到 k / 30 秒，按时钟拼一张、编一张，直到所有路都结束。
 *       为什么第一张单独拼：解码线程刚起，几路的第一帧还没出来，这时开始计时的话，开头几拍那几路取到的是 Empty，格子是黑的（推断，没实测过）
 */
static bool runComposeByClockEncodeLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    MosaicComposeStage& composeStage, EncodeStage& encodeStage) {
    // 第 1 步 第一张：每路阻塞地取第 0 帧（时间戳 0）
    ComposeResult composeResult = composeStage.composeNextMosaic(channelPtrs);
    if (composeResult != ComposeResult::Mosaic) {
        abortAllChannels(channelPtrs);
        return false;
    }
    if (!encodeStage.encodePicture(composeStage.getMosaicPicture())) {
        abortAllChannels(channelPtrs);
        return false;
    }

    // 第 2 步 主时钟开始计时，这一刻位置是 0
    MasterClock masterClock;
    masterClock.start();

    // 第 3 步 第 mosaicIndex 拍的目标位置 = mosaicIndex × 1000000 / 30 微秒（每拍 33333 微秒）。
    // 用 int64_t 先乘后除：每次都从 0 算，不会把每拍的舍入误差累加起来
    for (int64_t mosaicIndex = 1;; ++mosaicIndex) {
        masterClock.sleepUntilPositionUs(mosaicIndex * 1000000 / kM5MosaicFps);
        // 醒来后重新读一次时钟当作"现在"：sleep 可能多睡一点，用实际位置判断哪些帧到点了
        composeResult = composeStage.composeMosaicByClock(channelPtrs, masterClock.getPositionUs());
        if (composeResult == ComposeResult::AllChannelsEnded) {
            return encodeStage.drainEncoder();
        }
        if (composeResult != ComposeResult::Mosaic) {
            abortAllChannels(channelPtrs);
            return false;
        }
        if (!encodeStage.encodePicture(composeStage.getMosaicPicture())) {
            abortAllChannels(channelPtrs);
            return false;
        }
    }
}

/**
 * @brief 4 路不同帧率 → 按主时钟拼图 → 编码，写进 outputPath
 * @param[in] outputPath  输出路径
 * @param[in] tag         日志标签
 * @return 0 = 成功；1 = 失败
 * @note 第 1 步 打开 4 路；第 2 步 打开拼图段；第 3 步 打开编码段；第 4 步 起解码线程；
 *       第 5 步 主线程按时钟拼图编码；第 6 步 等解码线程结束；第 7 步 打印每一路的显示 / 重复 / 丢弃
 */
int runMosaicByClockEncodePipeline(const char* outputPath, const char* tag) {
    // 第 1 步 打开 4 路，设置帧率和停顿
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openChannelsWithTimestamps(channelPtrs)) {
        return 1;
    }

    // 第 2 步 打开拼图段
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        return 1;
    }

    // 第 3 步 打开编码段，stride 从大图取（同 M3）；帧率用拼图节拍 kM5MosaicFps
    const Nv12Picture& mosaicPicture = composeStage.getMosaicPicture();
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
    EncodeStage encodeStage;
    if (!encodeStage.open(encoderConfig, outputPath)) {
        return 1;
    }

    // 第 4 步 每路起一个解码线程
    const double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        DecodeChannel& channel = *channelPtr;
        decodeThreads.emplace_back([&channel] { channel.runDecodeLoop(); });
    }

    // 第 5 步 主线程按主时钟拼图、编码
    const bool isComposeEncodeOk = runComposeByClockEncodeLoop(channelPtrs, composeStage, encodeStage);

    // 第 6 步 等解码线程结束
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;

    // 第 7 步 打印每一路的结果。M5 有丢弃，"贴进的帧数 = 解出的帧数"不成立，所以不用 checkAndPrintChannelResults
    bool isChannelsOk = true;
    for (const std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        const int channelIndex         = channelPtr->getChannelIndex();
        const DecodeStage& decodeStage = channelPtr->getDecodeStage();
        LOGI(tag, "ch%d %d fps：解出 %d 帧（错误 %d），显示 %d，重复 %d，丢弃 %d", channelIndex,
            kM5ChannelInputs[channelIndex].fps, decodeStage.getDecodedFrameCount(), decodeStage.getErrorFrameCount(),
            composeStage.getDrawnFrameCount(channelIndex), composeStage.getRepeatedFrameCount(channelIndex),
            composeStage.getDroppedFrameCount(channelIndex));
        if (!channelPtr->isDecodeLoopOk() || decodeStage.getErrorFrameCount() > 0) {
            isChannelsOk = false;
        }
    }
    LOGI(tag, "拼了 %d 张大图，编码 %d 帧，用时 %.0f ms（实时速度，预期约 60000 ms）",
        composeStage.getComposedMosaicCount(), encodeStage.getEncodedFrameCount(), elapsedMs);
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
 * @note 见头文件
 */
int runM5MosaicByClock() {
    return runMosaicByClockEncodePipeline(kM5OutputPath, "M5");
}

/**
 * @brief M5 上屏版：输出到 FIFO
 * @return 0 = 成功；1 = 失败
 * @note 必须先有 gst 打开 FIFO 的读端，用 run_m4_on_board_with_mac.sh m5screen 运行
 */
int runM5MosaicByClockToFifo() {
    return runMosaicByClockEncodePipeline(kM4FifoPath, "M5screen");
}
