//
// Created by DEV on 2026/11/26.
//

#include "pipeline/mosaic_compose_stage.h"

#include "common/log.h"
#include "rga/rga_compositor.h"
#include <utility> // std::move

static const char* const kTag = "MosaicCompose";

/**
 * @brief 申请大图 buffer、涂黑，定好几行几列
 * @param[in] mosaicWidth           大图宽
 * @param[in] mosaicHeight          大图高
 * @param[in] requestedColumnCount  几列
 * @param[in] requestedRowCount     几行
 * @param[in] channelCount          一共几路
 * @return true = 成功；false = 失败
 * @note 第 1 步 检查参数、准备计数；第 2 步 申请大图 buffer；第 3 步 涂黑
 */
bool MosaicComposeStage::open(
    int mosaicWidth, int mosaicHeight, int requestedColumnCount, int requestedRowCount, int channelCount) {
    // 第 1 步 检查参数、准备计数
    if (mosaicBufferPtr) {
        LOGE(kTag, "open 只能调用一次");
        return false;
    }
    if (channelCount > requestedColumnCount * requestedRowCount) {
        LOGE(kTag, "%d 路放不进 %d×%d 个格子", channelCount, requestedColumnCount, requestedRowCount);
        return false;
    }
    columnCount = requestedColumnCount;
    rowCount    = requestedRowCount;
    // assign(个数, 值)：把 vector 变成"个数"个元素，全部是这个值。每一路一个计数
    isChannelEnded.assign(channelCount, false);
    drawnFrameCount.assign(channelCount, 0);
    repeatedFrameCount.assign(channelCount, 0);
    droppedFrameCount.assign(channelCount, 0);

    // 第 2 步 申请大图 buffer。用 DRM 类型的 buffer 组：申请到的是 DMA 内存，RGA 能写、编码器能读（零拷贝）
    MppBufferGroup rawMosaicGroup = nullptr;
    MPP_CHECK(mpp_buffer_group_get_internal(&rawMosaicGroup, MPP_BUFFER_TYPE_DRM), false);
    mosaicGroupPtr.reset(rawMosaicGroup);
    mosaicPicture   = makeAlignedNv12Picture(mosaicWidth, mosaicHeight);
    mosaicBufferPtr = allocNv12Buffer(mosaicGroupPtr.get(), mosaicPicture);
    if (!mosaicBufferPtr) {
        return false;
    }

    // 第 3 步 涂黑：新申请的 buffer 里内容不确定，没贴画面的格子（路数少于格子数时）要显示黑色
    if (!paintNv12PictureToBlack(mosaicPicture)) {
        return false;
    }

    LOGI(kTag, "大图 %dx%d，stride %dx%d，%d 列 × %d 行，每格 %dx%d", mosaicPicture.width, mosaicPicture.height,
        mosaicPicture.horStride, mosaicPicture.verStride, columnCount, rowCount, getCellRect(0).width,
        getCellRect(0).height);
    return true;
}

/**
 * @brief 拼下一张大图：每一路阻塞地从FrameQueue取 1 帧，贴进自己的格子
 * @param[in,out] channelPtrs  各路解码通道
 * @return Mosaic / AllChannelsEnded / Aborted / Error，含义见头文件
 * @note 每一路：第 1 步 从队列取一帧（会等）；第 2 步 填画面描述；第 3 步 RGA 缩放贴进格子。
 *       decodedFramePtr 在每圈结束时析构，帧的 buffer 还给解码器；RGA 是同步的，这时已经贴完了
 */
ComposeResult MosaicComposeStage::composeNextMosaic(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs) {
    bool hasDrawnAnyCell = false;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        const int channelIndex = channelPtr->getChannelIndex();
        if (isChannelEnded[channelIndex]) {
            continue;
        }

        // 第 1 步 取一帧，队列空了就等
        MppFramePtr decodedFramePtr;
        const PopResult popResult = channelPtr->getFrameQueue().pop(decodedFramePtr);
        if (popResult == PopResult::Aborted) {
            return ComposeResult::Aborted;
        }
        if (popResult == PopResult::EndOfStream) {
            isChannelEnded[channelIndex] = true;
            LOGI(kTag, "    ch%d 解完了（贴了 %d 帧），格子停在最后一帧", channelIndex, drawnFrameCount[channelIndex]);
            continue;
        }

        // 第 2 步 从解码帧读出 buffer、宽高、stride（不拷贝像素）
        Nv12Picture decodedPicture;
        if (!fillNv12Picture(decodedFramePtr.get(), decodedPicture)) {
            return ComposeResult::Error;
        }

        // 第 3 步 RGA 缩放，贴进这一路的格子
        if (!resizeNv12IntoRectByRga(decodedPicture, mosaicPicture, getCellRect(channelIndex))) {
            return ComposeResult::Error;
        }
        drawnFrameCount[channelIndex]++;
        hasDrawnAnyCell = true;
    }

    // 这一圈一个格子都没贴，说明所有路都结束了
    if (!hasDrawnAnyCell) {
        return ComposeResult::AllChannelsEnded;
    }
    composedMosaicCount++;
    return ComposeResult::Mosaic;
}

/**
 * @brief 按主时钟的位置拼一张大图：每一路贴“到点了的最新一帧”，没有到点的帧就保持上一帧
 * @param[in,out] channelPtrs      各路解码通道
 * @param[in]     clockPositionUs  主时钟现在的位置，单位微秒；时间戳 ≤ 它的帧算“到点了”
 * @return Mosaic / AllChannelsEnded / Aborted / Error，含义见头文件
 * @note 第 1 步 把这一路所有到点的帧都取出来，只留最新的一帧：画面要跟上时钟，旧帧贴了也会马上被盖掉，所以直接丢；
 *       第 2 步 有到点的帧就用 RGA 贴进格子；没有就不动格子（大图 buffer 里还是上一帧），只计一次重复
 */
ComposeResult MosaicComposeStage::composeMosaicByClock(
    std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs, int64_t clockPositionUs) {
    bool hasLiveChannel = false;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        const int channelIndex = channelPtr->getChannelIndex();
        if (isChannelEnded[channelIndex]) {
            continue;
        }

        // 第 1 步 取出所有到点的帧，只留最新的。每取到一帧，之前留着的那帧就被丢弃（latestDueFramePtr 被覆盖时自动释放）
        MppFramePtr latestDueFramePtr;
        while (true) {
            MppFramePtr dueFramePtr;
            const TryPopResult tryPopResult = channelPtr->getFrameQueue().tryPopIfDue(clockPositionUs, dueFramePtr);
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
                break; // NotDue 或 Empty：这一拍没有更多到点的帧了
            }
            if (latestDueFramePtr) {
                droppedFrameCount[channelIndex]++;
            }
            latestDueFramePtr = std::move(dueFramePtr);
        }

        // 第 2 步 有新帧就贴；没有的话，只要这一路还没结束，格子保持上一帧，计一次重复
        if (latestDueFramePtr) {
            Nv12Picture decodedPicture;
            if (!fillNv12Picture(latestDueFramePtr.get(), decodedPicture)) {
                return ComposeResult::Error;
            }
            // RGA 把解码帧（decodedPicture）缩放成格子大小，写进大图 buffer 里这一路的格子。
            // 只改这一个格子里的像素，别的格子保持上一次贴的画面；mosaicPicture 这个结构体本身不变（参数是 const&），
            // 变的是它的 mppBuf 指向的那块内存。RGA 是同步的，返回时已经写完：
            // 外面的 composeStage.getMosaicPicture() 拿到的就是这块 buffer，交给编码器编码
            // 图：doc/img/m2/rga_paste_into_cell.svg
            if (!resizeNv12IntoRectByRga(decodedPicture, mosaicPicture, getCellRect(channelIndex))) {
                return ComposeResult::Error;
            }
            drawnFrameCount[channelIndex]++;
        } else if (!isChannelEnded[channelIndex]) {
            repeatedFrameCount[channelIndex]++;
        }
        // 还没结束，或者这一拍刚好贴了最后一帧（贴完才发现结束），都算这一拍有活着的路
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
 * @note & ~1：把最低位清零，变成偶数。RGA 要求 NV12 的矩形 x、y、宽、高都是偶数。
 *       例：1920x1080、2 列 2 行 → 每格 960x540，第 3 个格子（cellIndex = 3）在 (960, 540)
 */
PictureRect MosaicComposeStage::getCellRect(int cellIndex) const {
    const int cellWidth   = (mosaicPicture.width / columnCount) & ~1;
    const int cellHeight  = (mosaicPicture.height / rowCount) & ~1;
    const int columnIndex = cellIndex % columnCount; // 第几列
    const int rowIndex    = cellIndex / columnCount; // 第几行
    // 指定成员初始化（C++20）：.x = …，按字段名赋值，不怕顺序写错
    return {.x = columnIndex * cellWidth, .y = rowIndex * cellHeight, .width = cellWidth, .height = cellHeight};
}
