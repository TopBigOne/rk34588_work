//
// Created by DEV on 2026/11/26.
//

#pragma once
#include "common/mpp_utils.h"
#include "common/nv12_picture.h"
#include "pipeline/DecodeChannel.h"
#include <memory>
#include <stdint.h>
#include <vector>

enum class ComposeResult {
    Mosaic,
    AllChannelsEnded,
    Aborted,
    Error,
};

class MosaicComposeStage {
public:
    bool open(int mosaicWidth, int mosaicHeight, int reqColumnCount, int reqRowCount, int channelCount);

    ComposeResult composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPrt);

    ComposeResult composeAlignedMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPrt, int64_t nowUs);

    int getRepeatFrameCount(int channelIndex) const {
        return repeatFrameCount[channelIndex];
    }
    int getDroppedFrameCount(int channelIndex) const {
        return dropFrameCount[channelIndex];
    }
    const Nv12Picture& getMosaicPicture() const {
        return mosaicPicture;
    }

    int getComposeMosaicCount() const {
        return composeMosaicCount;
    }

    int getDrawnFrameCount(int channelIndex) const {
        return drawFrameCount[channelIndex];
    }

private:
    PictureRect getCellRect(int cellIndex) const;
    MppBufferGroupPtr mosaicGroupPrt;
    MppBufferPtr mosaicBufferPtr;
    Nv12Picture mosaicPicture;
    int rowCount    = 0; // 行
    int columnCount = 0; // 列
    std::vector<bool> isChannelEnd;
    std::vector<int> drawFrameCount;
    std::vector<int> repeatFrameCount;
    std::vector<int> dropFrameCount;
    int composeMosaicCount = 0;
};
