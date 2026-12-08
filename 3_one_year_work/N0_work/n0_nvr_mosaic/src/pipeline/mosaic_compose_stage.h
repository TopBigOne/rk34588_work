//
// Created by DEV on 2026/11/26.
//

#pragma once
#include "common/mpp_utils.h"
#include "common/nv12_picture.h"
#include "pipeline/decode_channel.h"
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
    bool open(int mosaicWidth, int mosaicHeight, int requestedColumnCount, int requestedRowCount, int channelCount);

    ComposeResult composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);

    /**
     * @brief 按主时钟的位置拼一张大图（M5 起）：每一路贴“到点了的最新一帧”，没有到点的帧就保持上一帧
     * @param channelPtrs [in,out] 各路解码通道；从每一路的帧队列里不阻塞地取帧（tryPopIfDue）
     * @param clockPositionUs [in] 主时钟现在的位置，单位微秒（masterClock.getPositionUs()）；时间戳 ≤ 它的帧算“到点了”
     * @return Mosaic = 拼好一张（结果在 getMosaicPicture()）；AllChannelsEnded = 所有路都结束了；
     *         Aborted = 某个队列被叫停；Error = 填画面或 RGA 失败（原因已经打印）
     * @note 和 composeNextMosaic 的区别：那个每路阻塞地取 1 帧，拼图节奏由解码速度决定；这个由时钟决定节奏，每拍调一次。
     *       同一拍里一路有多帧到点，只贴最新的，前面的计入丢弃数（getDroppedFrameCount）；
     *       一路没有帧到点、也没结束，格子保持上一帧，计入重复数（getRepeatedFrameCount）
     */
    ComposeResult composeMosaicByClock(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, int64_t clockPositionUs);

    int getRepeatedFrameCount(int channelIndex) const {
        return repeatedFrameCount[channelIndex];
    }
    int getDroppedFrameCount(int channelIndex) const {
        return droppedFrameCount[channelIndex];
    }
    const Nv12Picture& getMosaicPicture() const {
        return mosaicPicture;
    }

    int getComposedMosaicCount() const {
        return composedMosaicCount;
    }

    int getDrawnFrameCount(int channelIndex) const {
        return drawnFrameCount[channelIndex];
    }

private:
    PictureRect getCellRect(int cellIndex) const;
    MppBufferGroupPtr mosaicGroupPtr;
    MppBufferPtr mosaicBufferPtr;
    Nv12Picture mosaicPicture;
    int rowCount    = 0; // 行
    int columnCount = 0; // 列
    std::vector<bool> isChannelEnded;
    std::vector<int> drawnFrameCount;
    std::vector<int> repeatedFrameCount;
    std::vector<int> droppedFrameCount;
    int composedMosaicCount = 0;
};
