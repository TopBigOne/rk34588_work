//
// Created by DEV on 2026/12/8.
//

#include "app/m5_self_test.h"

#include "common/log.h"
#include "common/mpp_utils.h"
#include "pipeline/frame_queue.h"
#include "sync/master_clock.h"
#include <cstdint>
#include <unistd.h> // usleep
#include <utility> // std::move

static const char* const kTag = "M5Test";

/**
 * @brief 检查一个条件，打印通过或失败；失败时 failedCount 加 1
 * @param[in]     isPassed     条件是否成立
 * @param[in]     description  这条检查的说明，例如 "没 start 时位置是 0"
 * @param[in]     actualValue  实际得到的值，打印出来方便对照
 * @param[in,out] failedCount  失败条数
 * @return 无
 * @note 失败也不停，接着检查后面的，最后一起看有几条没过
 */
static void checkCondition(bool isPassed, const char* description, int64_t actualValue, int& failedCount) {
    if (isPassed) {
        LOGI(kTag, "通过：%s（实际 %lld）", description, static_cast<long long>(actualValue));
        return;
    }
    LOGE(kTag, "失败：%s（实际 %lld）", description, static_cast<long long>(actualValue));
    failedCount++;
}

/**
 * @brief 申请一个只带时间戳、不带画面的 MppFrame
 * @param[in] ptsUs  时间戳，单位微秒
 * @return 新帧的 MppFramePtr；mpp_frame_init 失败时返回空的
 * @note mpp_frame_init 只申请 MppFrame 这个描述，没有 buffer，所以不需要解码器也能造帧
 */
static MppFramePtr allocFrameWithPts(int64_t ptsUs) {
    MppFrame rawFrame = nullptr;
    if (mpp_frame_init(&rawFrame) != MPP_OK) {
        return MppFramePtr();
    }
    mpp_frame_set_pts(rawFrame, ptsUs);
    return MppFramePtr(rawFrame);
}

/**
 * @brief 检查 MasterClock：没 start 时是 0；睡 100 ms 后位置在合理范围；sleepUntilPositionUs 睡够了才返回
 * @param[in,out] failedCount  失败条数
 * @return 无
 * @note 上限给了 10 ms 余量：usleep 只保证至少睡这么久，线程被调度回来还要一点时间
 */
static void checkMasterClock(int& failedCount) {
    MasterClock masterClock;
    checkCondition(masterClock.getPositionUs() == 0, "没 start 时位置是 0", masterClock.getPositionUs(), failedCount);
    masterClock.start();
    usleep(100 * 1000); // 100 ms
    const int64_t positionAfterSleepUs = masterClock.getPositionUs();
    checkCondition(positionAfterSleepUs >= 100000 && positionAfterSleepUs <= 110000,
        "睡 100 ms 后位置在 [100000, 110000]", positionAfterSleepUs, failedCount);
    masterClock.sleepUntilPositionUs(200000);
    const int64_t positionAfterWaitUs = masterClock.getPositionUs();
    checkCondition(positionAfterWaitUs >= 200000, "sleepUntilPositionUs(200000) 返回后位置 ≥ 200000",
        positionAfterWaitUs, failedCount);
}

/**
 * @brief 检查 FrameQueue::tryPopIfDue 的五种结果
 * @param[in,out] failedCount  失败条数
 * @return 无
 * @note 3 帧时间戳 0、33333、66666；按 clockPositionUs 一步步取，看每次的结果。
 *       static_cast<int>(result)：enum class 不会自动转成整数，要显式转换才能传给 actualValue
 */
static void checkTryPopIfDue(int& failedCount) {
    // 准备：队列里放 3 帧
    FrameQueue frameQueue(4);
    for (const int64_t ptsUs : {int64_t{0}, int64_t{33333}, int64_t{66666}}) {
        MppFramePtr framePtr = allocFrameWithPts(ptsUs);
        if (!framePtr) {
            checkCondition(false, "mpp_frame_init 成功", 0, failedCount);
            return;
        }
        frameQueue.push(std::move(framePtr));
    }

    // 时钟在 0：只有第 1 帧到点
    MppFramePtr poppedFramePtr;
    TryPopResult result = frameQueue.tryPopIfDue(0, poppedFramePtr);
    checkCondition(result == TryPopResult::Frame, "clockPositionUs=0：取到第 1 帧", static_cast<int>(result), failedCount);
    checkCondition(poppedFramePtr && mpp_frame_get_pts(poppedFramePtr.get()) == 0, "第 1 帧时间戳是 0",
        poppedFramePtr ? mpp_frame_get_pts(poppedFramePtr.get()) : -1, failedCount);

    result = frameQueue.tryPopIfDue(0, poppedFramePtr);
    checkCondition(result == TryPopResult::NotDue, "clockPositionUs=0 再取：NotDue（33333 还没到）",
        static_cast<int>(result), failedCount);

    // 时钟在 70000：后两帧都到点，连取两次
    result = frameQueue.tryPopIfDue(70000, poppedFramePtr);
    checkCondition(
        result == TryPopResult::Frame, "clockPositionUs=70000：取到第 2 帧", static_cast<int>(result), failedCount);
    result = frameQueue.tryPopIfDue(70000, poppedFramePtr);
    checkCondition(
        result == TryPopResult::Frame, "clockPositionUs=70000：取到第 3 帧", static_cast<int>(result), failedCount);
    checkCondition(poppedFramePtr && mpp_frame_get_pts(poppedFramePtr.get()) == 66666, "第 3 帧时间戳是 66666",
        poppedFramePtr ? mpp_frame_get_pts(poppedFramePtr.get()) : -1, failedCount);

    // 取空了：生产者还没 closeInput → Empty；closeInput 之后 → EndOfStream
    result = frameQueue.tryPopIfDue(70000, poppedFramePtr);
    checkCondition(result == TryPopResult::Empty, "取空以后：Empty", static_cast<int>(result), failedCount);

    frameQueue.closeInput();
    result = frameQueue.tryPopIfDue(70000, poppedFramePtr);
    checkCondition(
        result == TryPopResult::EndOfStream, "closeInput 以后：EndOfStream", static_cast<int>(result), failedCount);

    // 另一个队列 abort 之后 → Aborted
    FrameQueue abortedQueue(4);
    abortedQueue.abort();
    result = abortedQueue.tryPopIfDue(0, poppedFramePtr);
    checkCondition(result == TryPopResult::Aborted, "abort 以后：Aborted", static_cast<int>(result), failedCount);
}

/**
 * @brief M5 自测入口
 * @return 0 = 全部通过；1 = 有没通过的
 * @note 一共 12 条：MasterClock 3 条，tryPopIfDue 9 条
 */
int runM5SelfTest() {
    int failedCount = 0;
    checkMasterClock(failedCount);
    checkTryPopIfDue(failedCount);
    if (failedCount > 0) {
        LOGE(kTag, "M5 自测有 %d 条没通过", failedCount);
        return 1;
    }
    LOGI(kTag, "M5 自测全部通过");
    return 0;
}
