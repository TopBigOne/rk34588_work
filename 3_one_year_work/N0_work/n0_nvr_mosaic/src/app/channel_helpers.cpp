//
// Created by DEV on 2026/12/6.
//

#include "app/channel_helpers.h"

#include "app/app_config.h"
#include "common/log.h"

/**
 * @brief 按 kChannelInputs 建好 4 路通道并打开
 * @param[out] channelPtrs  建好的通道追加到这里
 * @return true = 都打开了；false = 某一路失败
 * @note std::make_unique<DecodeChannel>(参数…)：new 一个 DecodeChannel，交给 unique_ptr 管。
 *       用 unique_ptr 而不是直接放 DecodeChannel：DecodeChannel 里有 mutex，不能拷贝、移动，
 *       vector 扩容时要搬元素，只能放指针
 */
bool openAllChannels(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        channelPtrs.push_back(std::make_unique<DecodeChannel>(channelIndex, kFrameQueueCapacity));
        const ChannelInput& channelInput = kChannelInputs[channelIndex];
        if (!channelPtrs.back()->open(channelInput.streamPath, channelInput.codingType)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief 叫停所有通道
 * @param[in,out] channelPtrs  所有通道
 * @return 无
 * @note abort 会叫醒在 push / pop 里等的线程，它们看到 isAborted 就返回
 */
void abortAllChannels(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        channelPtr->getFrameQueue().abort();
    }
}

/**
 * @brief 检查并打印每一路的结果
 * @param[in] channelPtrs   所有通道
 * @param[in] composeStage  拼图段
 * @param[in] tag           日志标签
 * @return true = 每一路都正常；false = 有一路不正常
 * @note 每一路打一行：解码是否正常、正常帧、错误帧、贴进大图几帧、队列最多排过几帧
 */
bool checkAndPrintChannelResults(const std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    const MosaicComposeStage& composeStage, const char* tag) {
    bool isAllOk = true;
    for (const std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        const int channelIndex         = channelPtr->getChannelIndex();
        const DecodeStage& decodeStage = channelPtr->getDecodeStage();
        const int drawnFrameCount      = composeStage.getDrawnFrameCount(channelIndex);
        LOGI(tag, "    ch%d %s：解码%s，正常帧 %d，错误帧 %d，贴进大图 %d 帧，队列最多排过 %zu 帧", channelIndex,
            kChannelInputs[channelIndex].streamPath, channelPtr->isDecodeLoopOk() ? "正常" : "出错",
            decodeStage.getDecodedFrameCount(), decodeStage.getErrorFrameCount(), drawnFrameCount,
            channelPtr->getFrameQueue().getMaxQueuedFrameCount());
        // 三个条件都要满足：解码线程正常结束、没有错误帧、解出的每一帧都贴进了大图（M2～M4 不丢帧）
        if (!channelPtr->isDecodeLoopOk() || decodeStage.getErrorFrameCount() > 0
            || drawnFrameCount != decodeStage.getDecodedFrameCount()) {
            isAllOk = false;
        }
    }
    return isAllOk;
}
