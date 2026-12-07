//
// Created by DEV on 2026/11/26.
//

#include "mosaic_compose_stage.h"

#include "common/log.h"
#include "rga/rga_compositor.h"
#include <utility>
static const char* kTag = "MosaicCompose";

bool MosaicComposeStage::open(
    int mosaicWidth, int mosaicHeight, int reqColumnCount, int reqRowCount, int channelCount) {

    LOGD(kTag, "open()");
    // step 1:
    if (mosaicBufferPtr) {
        return false;
    }
    if (channelCount > reqColumnCount * reqRowCount) {
        LOGE(kTag, "%d 路放不进 %d×%d 个格子", channelCount, reqColumnCount, reqRowCount);
        return false;
    }
    columnCount = reqColumnCount;
    rowCount    = reqRowCount;
    isChannelEnd.assign(channelCount, false);
    drawFrameCount.assign(channelCount, 0);
    repeatFrameCount.assign(channelCount, 0);
    dropFrameCount.assign(channelCount, 0);

    MppBufferGroup rawGroup = nullptr;
    MPP_CHECK(mpp_buffer_group_get_internal(&rawGroup, MPP_BUFFER_TYPE_DRM), false);
    mosaicGroupPrt.reset(rawGroup);
    mosaicPicture   = makeAlignedNv12Picture(mosaicWidth, mosaicHeight);
    mosaicBufferPtr = allocNv12Buffer(mosaicGroupPrt.get(), mosaicPicture);
    if (!mosaicBufferPtr) {
        return false;
    }
    // step 3:
    if (!fillNv12PictureBlack(mosaicPicture)) {
        return false;
    }

    LOGI(kTag, "大图 %dx%d，stride %dx%d，%d 列 × %d 行，每格 %dx%d", mosaicPicture.width, mosaicPicture.height,
        mosaicPicture.horStride, mosaicPicture.verStride, columnCount, rowCount, getCellRect(0).width,
        getCellRect(0).height);
    return true;
}

ComposeResult MosaicComposeStage::composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPrt) {
    bool hasDrawAnyCell = false;
    for (std::unique_ptr<DecodeChannel>& decodeChannel : channelPrt) {
        const int channelIndex = decodeChannel->getChannelIndex();
        if (isChannelEnd[channelIndex]) {
            continue;
        }
        // step 1:
        MppFramePtr mppFramePtr;
        auto popResult = decodeChannel->getFrameQueue().pop(mppFramePtr);
        if (popResult == PopResult::Aborted) {
            return ComposeResult::Aborted;
        }
        if (popResult == PopResult::EndOfStream) {
            isChannelEnd[channelIndex] = true;
            LOGI(kTag, "    ch%d 解完了（贴了 %d 帧），格子停在最后一帧", channelIndex, drawFrameCount[channelIndex]);
            continue;
        }
        // step 2:
        Nv12Picture decodePicture;
        if (!describeDecodeFrame(mppFramePtr.get(), decodePicture)) {
            return ComposeResult::Error;
        }
        // step 3:
        if (!resizeNv12IntoRectByRga(decodePicture, mosaicPicture, getCellRect(channelIndex))) {
            return ComposeResult::Error;
        }
        drawFrameCount[channelIndex]++;
        hasDrawAnyCell = true;
    }

    if (!hasDrawAnyCell) {
        return ComposeResult::AllChannelsEnded;
    }
    composeMosaicCount++;
    return ComposeResult::Mosaic;
}


ComposeResult MosaicComposeStage::composeAlignedMosaic(
    std::vector<std::unique_ptr<DecodeChannel>>& channelPrt, int64_t nowUs) {
    bool hasLiveChannel = false;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPrt) {
        int channelIndex = channelPtr->getChannelIndex();
        if (isChannelEnd[channelIndex]) {
            continue;
        }
        // step 1:
        MppFramePtr latestDueFramePtr;
        while (true) {
            MppFramePtr dueFramePtr;
            auto tryPopResult = channelPtr->getFrameQueue().tryPopIfDue(nowUs, dueFramePtr);
            if (tryPopResult == TryPopResult::Aborted) {
                return ComposeResult::Aborted;
            }
            if (tryPopResult == TryPopResult::EndOfStream) {
                isChannelEnd[channelIndex] = true;
                LOGI(kTag, "    ch%d 解完了（显示 %d、重复 %d、丢弃 %d），格子停在最后一帧", channelIndex,
                    drawFrameCount[channelIndex], repeatFrameCount[channelIndex], dropFrameCount[channelIndex]);
                break;
            }
            if (tryPopResult != TryPopResult::Frame) {
                break;
            }
            if (latestDueFramePtr) {
                dropFrameCount[channelIndex]++;
            }
            latestDueFramePtr = std::move(dueFramePtr);
        }
        // step 2: 有新帧就贴，木有的话，这一路也没有结束，格子保持上一帧
        if (latestDueFramePtr) {
            Nv12Picture decodeNv12Picture;
            if (!describeDecodeFrame(latestDueFramePtr.get(), decodeNv12Picture)) {
                return ComposeResult::Error;
            }
            if (!resizeNv12IntoRectByRga(decodeNv12Picture, mosaicPicture, getCellRect(channelIndex))) {
                return ComposeResult::Error;
            }
            drawFrameCount[channelIndex]++;
        } else if (!isChannelEnd[channelIndex]) {
            repeatFrameCount[channelIndex]++;
        }
        if (!isChannelEnd[channelIndex] || latestDueFramePtr) {
            hasLiveChannel = true;
        }
    }
    if (!hasLiveChannel) {
        return ComposeResult::AllChannelsEnded;
    }
    composeMosaicCount++;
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
