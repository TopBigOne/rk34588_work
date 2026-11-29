#include "sink/http_flv_hub.h"

#include <algorithm>

AccessUnitQueue *HttpFlvHub::registerSession() {
    std::lock_guard<std::mutex> lock(mutex);
    sessionQueuePtrs.push_back(std::make_unique<AccessUnitQueue>(sessionQueueCapacity));
    AccessUnitQueue *sessionQueue = sessionQueuePtrs.back().get();
    if (isAborted) {
        sessionQueue->abort();
    }
    return sessionQueue;
}

void HttpFlvHub::unregisterSession(AccessUnitQueue *sessionQueue) {
    std::lock_guard<std::mutex> lock(mutex);
    sessionQueuePtrs.erase(std::remove_if(sessionQueuePtrs.begin(), sessionQueuePtrs.end(),
                                          [sessionQueue](const std::unique_ptr<AccessUnitQueue> &queuePtr) {
                                              return queuePtr.get() == sessionQueue;
                                          }),
                           sessionQueuePtrs.end());
}

void HttpFlvHub::publish(const SharedTimedAccessUnit &timedUnitPtr) {
    std::lock_guard<std::mutex> lock(mutex);
    for (const std::unique_ptr<AccessUnitQueue> &queuePtr : sessionQueuePtrs) {
        queuePtr->push(timedUnitPtr); // push 不会阻塞：队列满了就丢帧
    }
}

void HttpFlvHub::abortAllSessions() {
    std::lock_guard<std::mutex> lock(mutex);
    isAborted = true;
    for (const std::unique_ptr<AccessUnitQueue> &queuePtr : sessionQueuePtrs) {
        queuePtr->abort();
    }
}

int HttpFlvHub::getSessionCount() const {
    std::lock_guard<std::mutex> lock(mutex);
    return static_cast<int>(sessionQueuePtrs.size());
}
