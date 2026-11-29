// RTMP 推流线程：帧循环把帧放进队列（不等网络），本线程取出来推给服务器。
// 断了每 2 秒重连一次；(重)连上后先等关键帧，并通过 onNeedKeyFrame 让编码器马上出一个 IDR
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

#include "pipeline/access_unit_queue.h"
#include "sink/ffmpeg_rtmp_publisher.h"

class RtmpPushWorker {
public:
    RtmpPushWorker(std::string requestedUrl, ParameterSets requestedParameterSets, size_t requestedQueueCapacity,
                   std::function<void()> requestedOnNeedKeyFrame);
    ~RtmpPushWorker();
    RtmpPushWorker(const RtmpPushWorker &) = delete;
    RtmpPushWorker &operator=(const RtmpPushWorker &) = delete;

    void start();
    void stop();
    void pushAccessUnit(const SharedTimedAccessUnit &timedUnitPtr) { queue.push(timedUnitPtr); }

    bool isConnected() const { return isPublisherOpen; }
    int64_t getSentFrameCount() const { return sentFrameCount; }
    int64_t getQueueDroppedCount() const { return queue.getDroppedCount(); }
    int64_t getConnectCount() const { return connectCount; }

private:
    void runLoop();

    const std::string url;
    const ParameterSets parameterSets;
    const std::function<void()> onNeedKeyFrame;
    AccessUnitQueue queue;
    FfmpegRtmpPublisher publisher;
    std::thread workerThread;
    std::atomic<bool> isStopping{false};
    std::atomic<bool> isPublisherOpen{false};
    std::atomic<int64_t> sentFrameCount{0};
    std::atomic<int64_t> connectCount{0};
};
