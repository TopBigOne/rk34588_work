#include "pipeline/encoded_frame_queue.h"

#include <utility>

#include "common/log.h"

static const char *const kTag = "EncodedFrameQueue";

EncodedFrameQueue::EncodedFrameQueue(size_t requestedCapacityFrameCount, std::string requestedLogName,
                                     bool requestedShouldAlarmOnDrop)
    : capacityFrameCount(requestedCapacityFrameCount), logName(std::move(requestedLogName)),
      shouldAlarmOnDrop(requestedShouldAlarmOnDrop) {}

void EncodedFrameQueue::push(QueuedEncodedFrame queuedFrame) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (isInputClosed) {
            return;
        }
        // 第 1 步 正在丢：不是关键帧就接着丢。被丢的帧带着新流参数（刚重连上）的话，转交给下一个放进去的帧
        const bool isKeyFrame = queuedFrame.framePtr && queuedFrame.framePtr->isKeyFrame;
        if (isDroppingUntilKeyFrame && !isKeyFrame) {
            droppedFrameCount++;
            if (queuedFrame.newStreamInfoPtr) {
                pendingStreamInfoPtr = std::move(queuedFrame.newStreamInfoPtr);
            }
            return;
        }
        // 第 2 步 满了：开始丢，直到下一个关键帧（这一帧是关键帧也丢：放不下）
        if (queuedFrames.size() >= capacityFrameCount) {
            if (!isDroppingUntilKeyFrame) {
                if (shouldAlarmOnDrop) {
                    LOGE(kTag, "%s 满了（%zu 帧），丢到下一个关键帧（累计丢 %lld 帧）", logName.c_str(),
                         capacityFrameCount, static_cast<long long>(droppedFrameCount + 1));
                } else {
                    LOGW(kTag, "%s 满了（%zu 帧），丢到下一个关键帧（累计丢 %lld 帧）", logName.c_str(),
                         capacityFrameCount, static_cast<long long>(droppedFrameCount + 1));
                }
            }
            isDroppingUntilKeyFrame = true;
            isGapPending = true;
            droppedFrameCount++;
            if (queuedFrame.newStreamInfoPtr) {
                pendingStreamInfoPtr = std::move(queuedFrame.newStreamInfoPtr);
            }
            return;
        }
        // 第 3 步 放进去：丢过帧的话，这一帧（一定是关键帧）标上 isAfterGap
        isDroppingUntilKeyFrame = false;
        if (isGapPending) {
            queuedFrame.isAfterGap = true;
            isGapPending = false;
        }
        if (pendingStreamInfoPtr && !queuedFrame.newStreamInfoPtr) {
            queuedFrame.newStreamInfoPtr = std::move(pendingStreamInfoPtr);
        }
        pendingStreamInfoPtr.reset();
        queuedFrames.push_back(std::move(queuedFrame));
        if (queuedFrames.size() > maxQueuedFrameCount) {
            maxQueuedFrameCount = queuedFrames.size();
        }
    }
    notEmpty.notify_one();
}

EncodedPopResult EncodedFrameQueue::pop(QueuedEncodedFrame &queuedFrame) {
    std::unique_lock<std::mutex> lock(mutex);
    notEmpty.wait(lock, [this] { return !queuedFrames.empty() || isInputClosed; });
    if (queuedFrames.empty()) {
        return EncodedPopResult::EndOfStream;
    }
    queuedFrame = std::move(queuedFrames.front());
    queuedFrames.pop_front();
    return EncodedPopResult::Frame;
}

void EncodedFrameQueue::closeInput() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        isInputClosed = true;
    }
    notEmpty.notify_all();
}

int64_t EncodedFrameQueue::getDroppedFrameCount() const {
    std::lock_guard<std::mutex> lock(mutex);
    return droppedFrameCount;
}

size_t EncodedFrameQueue::getMaxQueuedFrameCount() const {
    std::lock_guard<std::mutex> lock(mutex);
    return maxQueuedFrameCount;
}
