//
// Created by DEV on 2026/12/8.
//

#include "m5_self_test.h"

#include "common/log.h"
#include "common/mpp_utils.h"
#include "pipeline/frame_queue.h"
#include "sync/master_clock.h"
#include <cstdint>
#include <istream>
#include <unistd.h>

static const char* const kTag = "M5Test";

/**
 * 检查一个条件，不成立就打印出来
 * @param isPassed
 * @param description
 * @param actualValue
 * @param failedCount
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
 * 造一个只带时间戳，不带画面的MppFrame
 * @param ptsUs
 * @return
 */
static MppFramePtr makeFrameWithPts(int64_t ptsUs) {
    MppFrame frame = nullptr;
    if (mpp_frame_init(&frame) != MPP_OK) {
        return MppFramePtr();
    }
    mpp_frame_set_pts(frame, ptsUs);
    return MppFramePtr(frame);
}

/**
 * 检查MasterClock
 * @param failedCount
 */
static void checkMasterClock(int& failedCount) {
    MasterClock clock;
    checkCondition(clock.getPositionUs() == 0, "没 start 时位置是 0", clock.getPositionUs(), failedCount);
    clock.start();
    usleep(100 * 1000);
    const int64_t positionAfterSleepUs = clock.getPositionUs();
    checkCondition(positionAfterSleepUs >= 100000 && positionAfterSleepUs <= 110000, "睡 100 ms 后位置在 [100000, 110000]",
                   positionAfterSleepUs, failedCount);
    clock.sleepUntilPositionUs(200000);
    const int64_t positionAfterWaitUs = clock.getPositionUs();
    checkCondition(positionAfterWaitUs >= 200000, "sleepUntilPositionUs(200000) 返回后位置 ≥ 200000", positionAfterWaitUs,
                   failedCount);
}
/**
 * @brief 检查 FrameQueue::tryPopIfDue
 * @param[in,out] failedCount  失败条数
 * @return 无
 * @note 3 帧时间戳 0、33333、66666；按 nowUs 一步步取，看每次的结果
 */
static void checkTryPopIfDue(int& failedCount) {
    FrameQueue frameQueue(4);
    for (const int64_t ptsUs : {int64_t{0}, int64_t{33333}, int64_t{66666}}) {
        MppFramePtr framePtr = makeFrameWithPts(ptsUs);
        if (!framePtr) {
            checkCondition(false, "mpp_frame_init 成功", 0, failedCount);
            return;
        }
        frameQueue.push(std::move(framePtr));
    }

    MppFramePtr framePtr;
    TryPopResult result = frameQueue.tryPopIfDue(0, framePtr);
    checkCondition(result == TryPopResult::Frame, "nowUs=0：取到第 1 帧", static_cast<int>(result), failedCount);
    checkCondition(framePtr && mpp_frame_get_pts(framePtr.get()) == 0, "第 1 帧时间戳是 0",
        framePtr ? mpp_frame_get_pts(framePtr.get()) : -1, failedCount);

    result = frameQueue.tryPopIfDue(0, framePtr);
    checkCondition(
        result == TryPopResult::NotDue, "nowUs=0 再取：NotDue（33333 还没到）", static_cast<int>(result), failedCount);

    result = frameQueue.tryPopIfDue(70000, framePtr);
    checkCondition(result == TryPopResult::Frame, "nowUs=70000：取到第 2 帧", static_cast<int>(result), failedCount);
    result = frameQueue.tryPopIfDue(70000, framePtr);
    checkCondition(result == TryPopResult::Frame, "nowUs=70000：取到第 3 帧", static_cast<int>(result), failedCount);
    checkCondition(framePtr && mpp_frame_get_pts(framePtr.get()) == 66666, "第 3 帧时间戳是 66666",
        framePtr ? mpp_frame_get_pts(framePtr.get()) : -1, failedCount);

    result = frameQueue.tryPopIfDue(70000, framePtr);
    checkCondition(result == TryPopResult::Empty, "取空以后：Empty", static_cast<int>(result), failedCount);

    frameQueue.closeInput();
    result = frameQueue.tryPopIfDue(70000, framePtr);
    checkCondition(
        result == TryPopResult::EndOfStream, "closeInput 以后：EndOfStream", static_cast<int>(result), failedCount);

    FrameQueue abortedQueue(4);
    abortedQueue.abort();
    result = abortedQueue.tryPopIfDue(0, framePtr);
    checkCondition(result == TryPopResult::Aborted, "abort 以后：Aborted", static_cast<int>(result), failedCount);
}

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
