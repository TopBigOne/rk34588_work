#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "pipeline/timed_access_unit.h"

enum class QueuePopResult { Ok, Timeout, Aborted };

// 一个 HTTP-FLV 客户端一个队列：编码线程 push，客户端的连接线程 pop。
// 客户端太慢、队列满了：清空队列，丢帧直到下一个关键帧（P 帧丢了后面的帧都会花），编码线程永远不等
class AccessUnitQueue {
public:
    explicit AccessUnitQueue(size_t requestedCapacity) : capacity(requestedCapacity) {}

    void push(const SharedTimedAccessUnit &timedUnitPtr);
    QueuePopResult pop(SharedTimedAccessUnit &outputUnitPtr, int timeoutMs);
    void abort();

    int64_t getDroppedCount() const;

private:
    mutable std::mutex mutex;
    std::condition_variable notEmptyCondition;
    std::deque<SharedTimedAccessUnit> unitPtrs;
    const size_t capacity;
    bool isWaitingForKeyFrame = false;
    bool isAborted = false;
    int64_t droppedCount = 0;
};
