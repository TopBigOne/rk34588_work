// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/pipeline/access_unit_queue.cpp
#include "pipeline/access_unit_queue.h"

#include <chrono>

void AccessUnitQueue::push(const SharedTimedAccessUnit &timedUnitPtr) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (isAborted) {
            return;
        }
        if (unitPtrs.size() >= capacity) {
            droppedCount += static_cast<int64_t>(unitPtrs.size());
            unitPtrs.clear();
            isWaitingForKeyFrame = true;
        }
        if (isWaitingForKeyFrame && !timedUnitPtr->accessUnit.isKeyFrame) {
            ++droppedCount;
            return;
        }
        isWaitingForKeyFrame = false;
        unitPtrs.push_back(timedUnitPtr);
    }
    notEmptyCondition.notify_one();
}

QueuePopResult AccessUnitQueue::pop(SharedTimedAccessUnit &outputUnitPtr, int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex);
    const bool isReady = notEmptyCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                                    [this] { return isAborted || !unitPtrs.empty(); });
    if (isAborted) {
        return QueuePopResult::Aborted;
    }
    if (!isReady) {
        return QueuePopResult::Timeout;
    }
    outputUnitPtr = unitPtrs.front();
    unitPtrs.pop_front();
    return QueuePopResult::Ok;
}

void AccessUnitQueue::abort() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        isAborted = true;
        unitPtrs.clear();
    }
    notEmptyCondition.notify_all();
}

int64_t AccessUnitQueue::getDroppedCount() const {
    std::lock_guard<std::mutex> lock(mutex);
    return droppedCount;
}
