//
// Created by DEV on 2026/11/26.
//

#include "mosaic_compose_stage.h"

#include "common/log.h"
#include "rga/rga_compositor.h"
#include <utility>
static const char* kTag = "MosaicCompose";

bool MosaicComposeStage::open(
    int mosaicWidth, int mosaicHeight, int requestedColumnCount, int requestedRowCount, int channelCount) {

    LOGD(kTag, "open()");
    // step 1:
    if (mosaicBufferPtr) {
        return false;
    }
    if (channelCount > requestedColumnCount * requestedRowCount) {
        LOGE(kTag, "%d 路放不进 %d×%d 个格子", channelCount, requestedColumnCount, requestedRowCount);
        return false;
    }
    columnCount = requestedColumnCount;
    rowCount    = requestedRowCount;
    isChannelEnded.assign(channelCount, false);
    drawnFrameCount.assign(channelCount, 0);
    repeatedFrameCount.assign(channelCount, 0);
    droppedFrameCount.assign(channelCount, 0);

    MppBufferGroup rawGroup = nullptr;
    MPP_CHECK(mpp_buffer_group_get_internal(&rawGroup, MPP_BUFFER_TYPE_DRM), false);
    mosaicGroupPtr.reset(rawGroup);
    mosaicPicture   = makeAlignedNv12Picture(mosaicWidth, mosaicHeight);
    mosaicBufferPtr = allocNv12Buffer(mosaicGroupPtr.get(), mosaicPicture);
    if (!mosaicBufferPtr) {
        return false;
    }
    // step 3:
    if (!paintNv12PictureToBlack(mosaicPicture)) {
        return false;
    }

    LOGI(kTag, "大图 %dx%d，stride %dx%d，%d 列 × %d 行，每格 %dx%d", mosaicPicture.width, mosaicPicture.height,
        mosaicPicture.horStride, mosaicPicture.verStride, columnCount, rowCount, getCellRect(0).width,
        getCellRect(0).height);
    return true;
}

ComposeResult MosaicComposeStage::composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    bool hasDrawnAnyCell = false;
    for (std::unique_ptr<DecodeChannel>& decodeChannel : channelPtrs) {
        const int channelIndex = decodeChannel->getChannelIndex();
        if (isChannelEnded[channelIndex]) {
            continue;
        }
        // step 1:
        MppFramePtr mppFramePtr;
        auto popResult = decodeChannel->getFrameQueue().pop(mppFramePtr);
        if (popResult == PopResult::Aborted) {
            return ComposeResult::Aborted;
        }
        if (popResult == PopResult::EndOfStream) {
            isChannelEnded[channelIndex] = true;
            LOGI(kTag, "    ch%d 解完了（贴了 %d 帧），格子停在最后一帧", channelIndex, drawnFrameCount[channelIndex]);
            continue;
        }
        // step 2:
        Nv12Picture decodePicture;
        if (!fillNv12Picture(mppFramePtr.get(), decodePicture)) {
            return ComposeResult::Error;
        }
        // step 3:
        if (!resizeNv12IntoRectByRga(decodePicture, mosaicPicture, getCellRect(channelIndex))) {
            return ComposeResult::Error;
        }
        drawnFrameCount[channelIndex]++;
        hasDrawnAnyCell = true;
    }

    if (!hasDrawnAnyCell) {
        return ComposeResult::AllChannelsEnded;
    }
    composedMosaicCount++;
    return ComposeResult::Mosaic;
}

/**
 * @brief 按主时钟的位置拼一张大图：每一路贴“到点了的最新一帧”，没有到点的帧就保持上一帧
 * @param channelPtrs [in,out] 各路解码通道
 * @param clockPositionUs [in] 主时钟现在的位置，单位微秒；时间戳 ≤ 它的帧算“到点了”
 * @return Mosaic / AllChannelsEnded / Aborted / Error，含义见头文件
 * @note 第 1 步 把这一路所有到点的帧都取出来，只留最新的一帧：画面要跟上时钟，旧帧贴了也会马上被盖掉，所以直接丢；
 *       第 2 步 有到点的帧就用 RGA 贴进格子；没有就不动格子（大图 buffer 里还是上一帧），只计一次重复
 */
ComposeResult MosaicComposeStage::composeMosaicByClock(
    std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, int64_t clockPositionUs) {
    bool hasLiveChannel = false;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        int channelIndex = channelPtr->getChannelIndex();
        if (isChannelEnded[channelIndex]) {
            continue;
        }
        // step 1:
        MppFramePtr latestDueFramePtr;
        while (true) {
            MppFramePtr dueFramePtr;
            auto tryPopResult = channelPtr->getFrameQueue().tryPopIfDue(clockPositionUs, dueFramePtr);
            if (tryPopResult == TryPopResult::Aborted) {
                return ComposeResult::Aborted;
            }
            if (tryPopResult == TryPopResult::EndOfStream) {
                isChannelEnded[channelIndex] = true;
                LOGI(kTag, "    ch%d 解完了（显示 %d、重复 %d、丢弃 %d），格子停在最后一帧", channelIndex,
                    drawnFrameCount[channelIndex], repeatedFrameCount[channelIndex], droppedFrameCount[channelIndex]);
                break;
            }
            if (tryPopResult != TryPopResult::Frame) {
                break;
            }
            if (latestDueFramePtr) {
                droppedFrameCount[channelIndex]++;
            }
            latestDueFramePtr = std::move(dueFramePtr);
        }
        // step 2: 有新帧就贴，木有的话，这一路也没有结束，格子保持上一帧
        if (latestDueFramePtr) {
            Nv12Picture decodeNv12Picture;
            if (!fillNv12Picture(latestDueFramePtr.get(), decodeNv12Picture)) {
                return ComposeResult::Error;
            }
            if (!resizeNv12IntoRectByRga(decodeNv12Picture, mosaicPicture, getCellRect(channelIndex))) {
                return ComposeResult::Error;
            }
            drawnFrameCount[channelIndex]++;
        } else if (!isChannelEnded[channelIndex]) {
            repeatedFrameCount[channelIndex]++;
        }
        if (!isChannelEnded[channelIndex] || latestDueFramePtr) {
            hasLiveChannel = true;
        }
    }
    if (!hasLiveChannel) {
        return ComposeResult::AllChannelsEnded;
    }
    composedMosaicCount++;
    return ComposeResult::Mosaic;
}

/**
 * @brief 算格子位置
 * @param[in] cellIndex  格子编号
 * @return 格子的矩形
 * @note & ~1：把最低位清零，变成偶数。RGA 要求 NV12 的矩形 x、y、宽、高都是偶数
 */
PictureRect MosaicComposeStage::getCellRect(int cellIndex) const {
    const int cellWidth   = (mosaicPicture.width / columnCount) & ~1;
    const int cellHeight  = (mosaicPicture.height / rowCount) & ~1;
    const int columnIndex = cellIndex % columnCount; // 第几列
    const int rowIndex    = cellIndex / columnCount; // 第几行
    return {.x = columnIndex * cellWidth, .y = rowIndex * cellHeight, .width = cellWidth, .height = cellHeight};
}
