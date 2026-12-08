//
// Created by DEV on 2026/12/5.
//

#include "m2_compose_mosaic.h"

#include "app_config.h"
#include "channel_helpers.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_channel.h"
#include "pipeline/mosaic_compose_stage.h"
#include "sink/nv12_file_writer.h"
#include <memory>
#include <thread>
#include <unistd.h>
#include <vector>

static const char* const kTag = "M2";
/**
 * 这张大图，要不要存下来
 * @param mosaicIndex
 * @return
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
 * 拼图循环，一张一张拼大图
 * @param channelPtrs
 * @param composeStage
 * @param writer
 * @return
 */
static bool runComposeLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, MosaicComposeStage& composeStage,
    Nv12FileWriter& writer) {
    LOGD(kTag, "%s", "runComposeLoop()");
    while (true) {
        auto composeResult = composeStage.composeNextMosaic(channelPtrs);
        if (composeResult == ComposeResult::AllChannelsEnded) {
            return true;
        }
        if (composeResult != ComposeResult::Mosaic) {
            abortAllChannel(channelPtrs);
            return false;
        }
        int mosaicIndex = composeStage.getComposedMosaicCount() - 1;
        if (isSnapshotMosaic(mosaicIndex)) {
            if (!writer.writePicture(composeStage.getMosaicPicture())) {
                abortAllChannel(channelPtrs);
                return false;
            }
            LOGI(kTag, "存下第 %d 张大图", mosaicIndex);
        }
    }
}

int runM2ComposeMosaic() {
    LOGD(kTag, "%s", "runComposeLoop()");
    // step 1: 打开4个通道
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openAllChannel(channelPtrs)) {
        LOGE(kTag, "%s", " error in step 1");
        return 1;
    }

    // step 2: 打开拼图和抓图
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        LOGE(kTag, "%s", " error in step 2-1");
        return 1;
    }
    Nv12FileWriter snapshotFileWriter;
    if (!snapshotFileWriter.open(kM2SnapshotPath)) {
        LOGE(kTag, "%s", " error in step 2-2");
        return 1;
    }
    // step 3:
    double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        // 这个写法，不好理解，channelPtr 已经是引用类型，
        // *channelPtr 又是一个取值操作得到&channel，这么做不多余吗？
        // 为啥不直接用channelPtr，因为channelPtr 前面有& 了；
        DecodeChannel& channel = *channelPtr;
        decodeThreads.emplace_back([&channel] { channel.runDecodeLoop(); });
    }
    // step 4: 主线程拼图
    const bool isComposeOk = runComposeLoop(channelPtrs, composeStage, snapshotFileWriter);
    // step 5: 坐等解码线程结束
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;
    // step 6:
    const bool isChannelsOk = printAllChannelResult(channelPtrs, composeStage, kTag);
    int composedMosaicCount = composeStage.getComposedMosaicCount();
    LOGI(kTag, "拼了 %d 张大图，用时 %.0f ms，%.1f 张/秒", composedMosaicCount, elapsedMs,
        elapsedMs > 0 ? composedMosaicCount * 1000.0 / elapsedMs : 0.0);
    LOGI(kTag, "存了 %d 张大图到 %s", snapshotFileWriter.getWrittenFrameCount(), kM2SnapshotPath);
    if (!isComposeOk || !isChannelsOk) {
        LOGE(kTag, "失败：拼图%s，通道%s", isComposeOk ? "正常" : "出错", isChannelsOk ? "正常" : "不正常");
        return 1;
    }
    return 0;
}
