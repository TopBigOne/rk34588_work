#include "pipeline/client_frame_queue.h"

#include "common/log.h"

static const char *const kTag = "ClientFrameQueue";

ClientFrameQueue::ClientFrameQueue(size_t requestedCapacityFrameCount, int requestedQueueId)
    : capacityFrameCount(requestedCapacityFrameCount), queueId(requestedQueueId) {}

void ClientFrameQueue::pushOrDropUntilKeyFrame(std::shared_ptr<const AccessUnit> accessUnitPtr) {
    {
        std::lock_guard<std::mutex> queueLock(queueMutex);
        if (isAborted) {
            return;
        }
        // 满了：清空，从下一个关键帧重新开始
        if (accessUnitPtrs.size() >= capacityFrameCount) {
            droppedFrameCount += static_cast<int64_t>(accessUnitPtrs.size());
            LOGW(kTag, "客户端 %d 的队列满了（%zu 帧，发不动），清空，等下一个关键帧；累计丢 %lld 帧", queueId,
                 accessUnitPtrs.size(), static_cast<long long>(droppedFrameCount));
            accessUnitPtrs.clear();
            isWaitingForKeyFrame = true;
        }
        if (isWaitingForKeyFrame) {
            if (!accessUnitPtr->isKeyFrame) {
                return; // 还没等到关键帧：这一帧解不了，不放
            }
            isWaitingForKeyFrame = false;
        }
        accessUnitPtrs.push_back(std::move(accessUnitPtr));
    }
    frameAvailableCondition.notify_one();
}

bool ClientFrameQueue::popWait(std::shared_ptr<const AccessUnit> &accessUnitPtr) {
    std::unique_lock<std::mutex> queueLock(queueMutex);
    frameAvailableCondition.wait(queueLock, [this] { return isAborted || !accessUnitPtrs.empty(); });
    if (isAborted) {
        return false;
    }
    accessUnitPtr = std::move(accessUnitPtrs.front());
    accessUnitPtrs.pop_front();
    return true;
}

void ClientFrameQueue::abort() {
    {
        std::lock_guard<std::mutex> queueLock(queueMutex);
        isAborted = true;
        accessUnitPtrs.clear();
    }
    frameAvailableCondition.notify_all();
}

int64_t ClientFrameQueue::getDroppedFrameCount() const {
    std::lock_guard<std::mutex> queueLock(queueMutex);
    return droppedFrameCount;
}
