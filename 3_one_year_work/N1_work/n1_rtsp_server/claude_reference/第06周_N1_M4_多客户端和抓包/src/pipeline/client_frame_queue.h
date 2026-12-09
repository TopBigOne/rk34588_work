#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>

#include "media/access_unit.h"

/**
 * 一个客户端的有界帧队列：源线程 push，这个客户端的发送线程 pop。
 * 一帧用 shared_ptr<const AccessUnit> 在所有客户端的队列之间共享（只读），最后一个用完的释放。
 *
 * 规则：
 *   - 刚订阅时处于“等关键帧”状态：非关键帧直接丢，第一个关键帧来了才开始收（解码器必须从关键帧开始）
 *   - 满了（客户端发不动，比如 ffplay 暂停）：整个清空，回到“等关键帧”。只丢中间几帧的话后面的 P 帧参考不到，会花屏
 *   - push 从不阻塞：慢客户端不能拖慢源线程，也就不会拖慢别的客户端
 */
class ClientFrameQueue {
public:
    /**
     * @param[in] requestedCapacityFrameCount 最多攒几帧（默认 30 帧 ≈ 1 秒）
     * @param[in] requestedQueueId            打日志用的编号
     */
    ClientFrameQueue(size_t requestedCapacityFrameCount, int requestedQueueId);

    /**
     * @brief 源线程调：放一帧；满了就清空并丢到下一个关键帧
     * @param[in] accessUnitPtr 一帧（共享，只读）
     */
    void pushOrDropUntilKeyFrame(std::shared_ptr<const AccessUnit> accessUnitPtr);

    /**
     * @brief 发送线程调：阻塞等一帧
     * @param[out] accessUnitPtr 取到的帧
     * @return true = 取到了；false = 已 abort（源结束或客户端要走了）
     */
    bool popWait(std::shared_ptr<const AccessUnit> &accessUnitPtr);

    /**
     * @brief 唤醒并让 popWait 立即返回 false，之后的 push 都忽略
     */
    void abort();

    /**
     * @brief 因为队列满而丢掉的帧数
     */
    int64_t getDroppedFrameCount() const;

    int getQueueId() const { return queueId; }

private:
    const size_t capacityFrameCount;
    const int queueId;
    mutable std::mutex queueMutex;
    std::condition_variable frameAvailableCondition;
    std::deque<std::shared_ptr<const AccessUnit>> accessUnitPtrs;
    bool isWaitingForKeyFrame = true;
    bool isAborted = false;
    int64_t droppedFrameCount = 0;
};
