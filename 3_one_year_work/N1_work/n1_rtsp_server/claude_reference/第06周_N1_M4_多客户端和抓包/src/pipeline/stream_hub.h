#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "pipeline/client_frame_queue.h"
#include "source/access_unit_source.h"

/**
 * 一路源分发给多个客户端：一个源线程读帧，推进每个订阅者的 ClientFrameQueue。
 * 第一个订阅者到来时启动源线程，最后一个离开时停掉（摄像头、编码器不关，只是没人读）。
 * 文件源由源线程按帧率节流（所有客户端看到的是同一时刻的同一帧）。
 */
class StreamHub {
public:
    /**
     * @param[in] requestedSourcePtr    码流源，hub 接管
     * @param[in] requestedRewindSource 源线程每次启动前调（文件源回到第 0 帧）；可以为空
     */
    StreamHub(std::unique_ptr<AccessUnitSource> requestedSourcePtr, std::function<void()> requestedRewindSource);
    ~StreamHub();
    StreamHub(const StreamHub &) = delete;
    StreamHub &operator=(const StreamHub &) = delete;

    /**
     * @brief 加一个订阅者；源线程没在跑就启动它
     * @return 这个订阅者的队列
     */
    std::shared_ptr<ClientFrameQueue> subscribe();

    /**
     * @brief 去掉一个订阅者（abort 它的队列）；没人了就停源线程
     * @param[in] queuePtr subscribe 返回的队列
     */
    void unsubscribe(const std::shared_ptr<ClientFrameQueue> &queuePtr);

    /**
     * @brief 新订阅者要关键帧：源线程读下一帧前让编码器出 IDR（文件源无效）
     * @note 只设一个标志，真正调编码器在源线程里：编码器不在两个线程里同时用
     */
    void requestKeyFrame();

    const AccessUnitSource &getSource() const;

private:
    /**
     * @brief 源线程：读一帧 →（文件）节流、补时间 → 推给所有订阅者
     */
    void runSourceLoop();

    /**
     * @brief 停源线程并 join。调用时必须持有 lifecycleMutex
     */
    void stopSourceThreadLocked();

    std::unique_ptr<AccessUnitSource> sourcePtr;
    std::function<void()> rewindSource;

    std::mutex lifecycleMutex;   // 串起 subscribe / unsubscribe 里的“起线程 / 停线程”
    std::mutex subscribersMutex; // 保护 subscriberQueuePtrs：源线程分发时也要拿
    std::vector<std::shared_ptr<ClientFrameQueue>> subscriberQueuePtrs;
    int nextQueueId = 1;

    std::thread sourceThread;
    std::atomic<bool> isSourceRunning{false};
    std::atomic<bool> isStopRequested{false};
    std::atomic<bool> isKeyFrameRequested{false};
};
