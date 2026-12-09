//
// Created by DEV on 2026/11/26.
//

#pragma once
#include "common/mpp_utils.h"
#include "common/nv12_picture.h"
#include "pipeline/decode_channel.h"
#include <cstdint> // int64_t
#include <memory> // std::unique_ptr
#include <vector>

/** composeNextMosaic / composeMosaicByClock 的结果 */
enum class ComposeResult {
    Mosaic, // 拼好一张大图，结果在 getMosaicPicture()
    AllChannelsEnded, // 所有路都解完了，没有新画面可拼
    Aborted, // 某一路的帧队列被叫停（解码出错）
    Error, // 填画面或 RGA 失败（已打印原因）
};

/**
 * 拼图段：从各路的帧队列取帧，用 RGA 缩放后贴进一张大图（例如 2×2 宫格）。
 * 大图 buffer 只有一块，一直复用：每次只改有新帧的格子，没新帧的格子保持上一次的画面
 */
class MosaicComposeStage {
public:
    /**
     * @brief 申请大图 buffer、涂黑，定好几行几列
     * @param[in] mosaicWidth           大图宽，单位像素，例如 1920
     * @param[in] mosaicHeight          大图高，单位像素，例如 1080
     * @param[in] requestedColumnCount  几列
     * @param[in] requestedRowCount     几行
     * @param[in] channelCount          一共几路；不能超过 列数 × 行数
     * @return true = 成功；false = 放不下、申请 buffer 或涂黑失败（已打印原因）
     * @note 只能调用一次。大图 stride 按宽高对齐到 16（1920x1080 → 1920x1088）
     */
    bool open(int mosaicWidth, int mosaicHeight, int requestedColumnCount, int requestedRowCount, int channelCount);

    /**
     * @brief 拼下一张大图（M2～M4）：每一路阻塞地取 1 帧，贴进自己的格子
     * @param[in,out] channelPtrs  各路解码通道；从每一路的帧队列里 pop 一帧
     * @return Mosaic = 拼好一张；AllChannelsEnded = 所有路都结束了；Aborted = 某个队列被叫停；Error = 失败
     * @note 拼图节奏由最慢的那一路决定（等它的帧）。已经结束的路跳过，格子停在最后一帧
     */
    ComposeResult composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);

    /**
     * @brief 按主时钟的位置拼一张大图（M5 起）：每一路贴“到点了的最新一帧”，没有到点的帧就保持上一帧
     * @param[in,out] channelPtrs      各路解码通道；从每一路的帧队列里不阻塞地取帧（tryPopIfDue）
     * @param[in]     clockPositionUs  主时钟现在的位置，单位微秒（masterClock.getPositionUs()）；时间戳 ≤ 它的帧算“到点了”
     * @return Mosaic = 拼好一张（结果在 getMosaicPicture()）；AllChannelsEnded = 所有路都结束了；
     *         Aborted = 某个队列被叫停；Error = 填画面或 RGA 失败（原因已经打印）
     * @note 和 composeNextMosaic 的区别：那个每路阻塞地取 1 帧，拼图节奏由解码速度决定；这个由时钟决定节奏，每拍调一次。
     *       同一拍里一路有多帧到点，只贴最新的，前面的计入丢弃数（getDroppedFrameCount）；
     *       一路没有帧到点、也没结束，格子保持上一帧，计入重复数（getRepeatedFrameCount）
     */
    ComposeResult composeMosaicByClock(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, int64_t clockPositionUs);

    /**
     * @brief 某一路格子保持上一帧的次数（M5）
     * @param[in] channelIndex  第几路
     * @return 次数
     * @note 15 fps 那路每两拍有一拍没新帧，次数约等于总拍数的一半
     */
    int getRepeatedFrameCount(int channelIndex) const {
        return repeatedFrameCount[channelIndex];
    }

    /**
     * @brief 某一路到点了但没贴（被同一拍里更新的帧盖过）的帧数（M5）
     * @param[in] channelIndex  第几路
     * @return 帧数
     * @note 60 fps 那路每拍到点 2 帧，只贴 1 帧，丢弃数约等于总拍数
     */
    int getDroppedFrameCount(int channelIndex) const {
        return droppedFrameCount[channelIndex];
    }

    /**
     * @brief 当前拼好的大图
     * @return 大图的画面描述（只读引用）
     * @note buffer 一直是同一块，下一次 compose 会改它，要在那之前用完（编码或写文件）
     */
    const Nv12Picture& getMosaicPicture() const {
        return mosaicPicture;
    }

    /**
     * @brief 一共拼了几张大图
     * @return 张数
     * @note 用来验收
     */
    int getComposedMosaicCount() const {
        return composedMosaicCount;
    }

    /**
     * @brief 某一路一共贴进大图几帧
     * @param[in] channelIndex  第几路
     * @return 帧数
     * @note M2～M4 等于这一路解出的帧数；M5 = 解出的帧数 - 丢弃数
     */
    int getDrawnFrameCount(int channelIndex) const {
        return drawnFrameCount[channelIndex];
    }

private:
    /**
     * @brief 算第 cellIndex 个格子在大图里的位置和大小
     * @param[in] cellIndex  格子编号，从 0 开始，按行从左到右排
     * @return 格子的矩形，x、y、宽、高都是偶数
     * @note 只算，不改任何东西
     */
    PictureRect getCellRect(int cellIndex) const;

    MppBufferGroupPtr mosaicGroupPtr; // 大图 buffer 所在的 buffer 组
    MppBufferPtr mosaicBufferPtr; // 大图那一块 buffer，析构时还回组里
    Nv12Picture mosaicPicture; // 大图的描述（mppBuf 借用 mosaicBufferPtr 的那块）
    int rowCount    = 0; // 几行
    int columnCount = 0; // 几列
    std::vector<bool> isChannelEnded; // 每一路是不是已经结束
    std::vector<int> drawnFrameCount; // 每一路贴了几帧
    std::vector<int> repeatedFrameCount; // 每一路格子保持上一帧的次数（M5）
    std::vector<int> droppedFrameCount; // 每一路到点了但没贴的帧数（M5）
    int composedMosaicCount = 0; // 拼了几张大图
};
