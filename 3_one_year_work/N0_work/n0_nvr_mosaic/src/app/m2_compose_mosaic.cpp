//
// Created by DEV on 2026/12/5.
//

#include "app/m2_compose_mosaic.h"

#include "app/app_config.h"
#include "app/channel_helpers.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_channel.h"
#include "pipeline/mosaic_compose_stage.h"
#include "sink/nv12_file_writer.h"
#include <memory>
#include <thread>
#include <vector>

static const char* const kTag = "M2";

/**
 * @brief 第 mosaicIndex 张大图要不要存下来
 * @param[in] mosaicIndex  第几张大图，从 0 开始
 * @return true = 在 kM2SnapshotMosaicIndexes 里，要存；false = 不存
 * @note 范围 for 可以直接遍历 C 数组：编译器知道数组有几个元素
 */
static bool isSnapshotMosaic(int mosaicIndex) {
    for (int snapshotMosaicIndex : kM2SnapshotMosaicIndexes) {
        if (snapshotMosaicIndex == mosaicIndex) {
            return true;
        }
    }
    return false;
}

/**
 * @brief 拼图循环：一张一张拼大图，拼到要存的那几张就写进文件，直到所有路都结束
 * @param[in,out] channelPtrs         各路通道（解码线程已经在跑）
 * @param[in,out] composeStage        拼图段（已经 open）
 * @param[in,out] snapshotFileWriter  存大图的文件（已经 open）
 * @return true = 所有路正常结束；false = 拼图或写文件出错（已经叫停所有通道）
 * @note 出错时一定要 abortAllChannels：解码线程可能正卡在 push 里等空位，不叫停它们，主线程 join 时就永远等下去
 */
static bool runComposeSnapshotLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    MosaicComposeStage& composeStage, Nv12FileWriter& snapshotFileWriter) {
    while (true) {
        const ComposeResult composeResult = composeStage.composeNextMosaic(channelPtrs);
        if (composeResult == ComposeResult::AllChannelsEnded) {
            return true;
        }
        if (composeResult != ComposeResult::Mosaic) {
            abortAllChannels(channelPtrs); // Aborted：有一路解码出错；Error：RGA 出错。都要叫停其他通道
            return false;
        }
        // 刚拼好的这张是第几张：计数已经 +1 了，减 1 才是从 0 开始的序号
        const int mosaicIndex = composeStage.getComposedMosaicCount() - 1;
        if (isSnapshotMosaic(mosaicIndex)) {
            if (!snapshotFileWriter.writePicture(composeStage.getMosaicPicture())) {
                abortAllChannels(channelPtrs);
                return false;
            }
            LOGI(kTag, "存下第 %d 张大图", mosaicIndex);
        }
    }
}

/**
 * @brief M2：4 路解码 → 拼图 → 抽两张存文件
 * @return 0 = 成功；1 = 失败
 * @note 第 1 步 打开 4 路；第 2 步 打开拼图段和存图文件；第 3 步 每路起解码线程；
 *       第 4 步 主线程拼图；第 5 步 等解码线程结束；第 6 步 打印结果
 */
int runM2ComposeMosaic() {
    // 第 1 步 打开 4 路通道
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openAllChannels(channelPtrs)) {
        LOGE(kTag, "打开通道失败");
        return 1;
    }

    // 第 2 步 打开拼图段（申请大图 buffer）和存图文件
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        LOGE(kTag, "打开拼图段失败");
        return 1;
    }
    Nv12FileWriter snapshotFileWriter;
    if (!snapshotFileWriter.open(kM2SnapshotPath)) {
        LOGE(kTag, "打开存图文件失败");
        return 1;
    }

    // 第 3 步 每路起一个解码线程。
    // channelPtr 是 vector 里那个 unique_ptr 的引用，*channelPtr 才是 DecodeChannel 本身。
    // 先取出 DecodeChannel& channel，lambda 按引用捕获 channel：线程里直接用通道对象，和 unique_ptr 无关。
    // 直接捕获 [&channelPtr] 也能跑（它引用的是 vector 里的元素，起线程以后 vector 不再变），只是线程里要写 channelPtr->
    const double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        DecodeChannel& channel = *channelPtr;
        decodeThreads.emplace_back([&channel] { channel.runDecodeLoop(); });
    }

    // 第 4 步 主线程拼图
    const bool isComposeOk = runComposeSnapshotLoop(channelPtrs, composeStage, snapshotFileWriter);

    // 第 5 步 等解码线程结束（正常结束或被 abort 叫停）
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;

    // 第 6 步 打印结果
    const bool isChannelsOk       = checkAndPrintChannelResults(channelPtrs, composeStage, kTag);
    const int composedMosaicCount = composeStage.getComposedMosaicCount();
    LOGI(kTag, "拼了 %d 张大图，用时 %.0f ms，%.1f 张/秒", composedMosaicCount, elapsedMs,
        elapsedMs > 0 ? composedMosaicCount * 1000.0 / elapsedMs : 0.0);
    LOGI(kTag, "存了 %d 张大图到 %s", snapshotFileWriter.getWrittenFrameCount(), kM2SnapshotPath);
    if (!isComposeOk || !isChannelsOk) {
        LOGE(kTag, "失败：拼图%s，通道%s", isComposeOk ? "正常" : "出错", isChannelsOk ? "正常" : "不正常");
        return 1;
    }
    return 0;
}
