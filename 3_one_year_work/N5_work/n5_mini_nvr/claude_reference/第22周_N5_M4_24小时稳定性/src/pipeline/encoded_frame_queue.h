#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "common/encoded_frame.h"

// 一帧码流只存一份：接收线程 make_shared 一次，录像队列和解码队列各拿一个 shared_ptr，不拷贝数据
using EncodedFramePtr = std::shared_ptr<const EncodedFrame>;

struct QueuedEncodedFrame {
    EncodedFramePtr framePtr;
    std::shared_ptr<const StreamInfo> newStreamInfoPtr; // 非空：连上（或重连上）以后的第一帧，带上这次连接的流参数
    bool isAfterGap = false; // 这一帧前面少了帧（断过线或队列满丢过）：录像要 markDiscontinuity，解码要等关键帧
};

enum class EncodedPopResult {
    Frame,       // 取到一帧
    EndOfStream, // closeInput 过，而且队列空了
};

// 码流队列：一个线程 push、一个线程 pop。push 不阻塞（不能拖住接收线程，计划 4.2 队列表）：
// 满了就把这一帧和后面的帧都丢掉，直到下一个关键帧（丢 P 帧会花屏到下一个 IDR，不如整组丢）
class EncodedFrameQueue {
public:
    // shouldAlarmOnDrop：录像队列 = true，丢帧打 ERROR（正常运行不该满，满了是故障）；解码队列 = false，打 WARN
    EncodedFrameQueue(size_t requestedCapacityFrameCount, std::string requestedLogName, bool requestedShouldAlarmOnDrop);
    EncodedFrameQueue(const EncodedFrameQueue &) = delete;
    EncodedFrameQueue &operator=(const EncodedFrameQueue &) = delete;

    void push(QueuedEncodedFrame queuedFrame);
    EncodedPopResult pop(QueuedEncodedFrame &queuedFrame); // 阻塞
    void closeInput();

    int64_t getDroppedFrameCount() const;
    size_t getMaxQueuedFrameCount() const;

private:
    const size_t capacityFrameCount;
    const std::string logName;
    const bool shouldAlarmOnDrop;
    mutable std::mutex mutex;
    std::condition_variable notEmpty;
    std::deque<QueuedEncodedFrame> queuedFrames;
    bool isInputClosed = false;
    bool isDroppingUntilKeyFrame = false;
    bool isGapPending = false;                                // 下一帧放进去时标 isAfterGap
    std::shared_ptr<const StreamInfo> pendingStreamInfoPtr;  // 被丢掉的帧带着新流参数：转交给下一个放进去的帧
    int64_t droppedFrameCount = 0;
    size_t maxQueuedFrameCount = 0;
};
