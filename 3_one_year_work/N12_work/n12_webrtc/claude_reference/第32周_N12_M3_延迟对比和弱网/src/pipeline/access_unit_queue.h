// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/pipeline/access_unit_queue.h
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "pipeline/timed_access_unit.h"

enum class QueuePopResult { Ok, Timeout, Aborted };

// N12：RTMP 推流线程一个队列：帧循环 push，推流线程 pop（N7 里是一个 HTTP-FLV 客户端一个队列）。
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
