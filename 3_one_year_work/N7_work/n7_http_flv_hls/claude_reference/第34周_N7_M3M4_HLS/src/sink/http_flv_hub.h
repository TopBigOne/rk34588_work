#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

#include "pipeline/access_unit_queue.h"

// 编码线程 publish 一帧 → 放进每个在线客户端自己的队列。编码只做一次，多一个客户端只多一份发送
class HttpFlvHub {
public:
    explicit HttpFlvHub(size_t requestedSessionQueueCapacity) : sessionQueueCapacity(requestedSessionQueueCapacity) {}
    AccessUnitQueue *registerSession(); // 返回这个会话的队列（hub 持有，unregister 时释放）
    void unregisterSession(AccessUnitQueue *sessionQueue);
    void publish(const SharedTimedAccessUnit &timedUnitPtr);
    void abortAllSessions(); // 退出时调：所有会话的 pop 立刻返回 Aborted，之后注册的也直接是 aborted
    int getSessionCount() const;

private:
    mutable std::mutex mutex;
    std::vector<std::unique_ptr<AccessUnitQueue>> sessionQueuePtrs;
    const size_t sessionQueueCapacity;
    bool isAborted = false;
};
