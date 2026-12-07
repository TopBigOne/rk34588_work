//
// Created by DEV on 2026/12/6.
//

#include "channel_helpers.h"

#include "app_config.h"
/**

 * @param channelPtrs
 * @return

 */
bool openAllChannel(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (int i = 0; i < kChannelCount; ++i) {
        channelPtrs.push_back(std::make_unique<DecodeChannel>(i, kFrameQueueCapacity));
        if (!channelPtrs.back()->open(kChannelInputs[i].streamPath, kChannelInputs[i].codingType)) {
            return false;
        }
    }
    return true;
}
void abortAllChannel(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    for (std::unique_ptr<DecodeChannel>& decodeChannel : channelPtrs) {
        decodeChannel->getFrameQueue().abort();
    }
}

bool printAllChannelResult(
    std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, const MosaicComposeStage& composeStage, const char* tag) {
    LOGD(tag, "%s", "printAllChannelResult()");
    bool isAllOk = true;
    for (const std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        const int channelIndex         = channelPtr->getChannelIndex();
        const DecodeStage& decodeStage = channelPtr->getDecodeStage();
        const int drawnFrameCount      = composeStage.getDrawnFrameCount(channelIndex);
        LOGI(tag, "    ch%d %s：解码%s，正常帧 %d，错误帧 %d，贴进大图 %d 帧，队列最多排过 %zu 帧", channelIndex,
            kChannelInputs[channelIndex].streamPath, channelPtr->isDecodeLoopOk() ? "正常" : "出错",
            decodeStage.getDecodedFrameCount(), decodeStage.getErrorFrameCount(), drawnFrameCount,
            channelPtr->getFrameQueue().getMaxQueuedFrameCount());
        if (!channelPtr->isDecodeLoopOk() || decodeStage.getErrorFrameCount() > 0
            || drawnFrameCount != decodeStage.getDecodedFrameCount()) {
            isAllOk = false;
        }
    }
    return isAllOk;
}
