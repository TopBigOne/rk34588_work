#include "pipeline/stream_hub.h"

#include <algorithm>

#include "app/app_config.h"
#include "common/frame_pacer.h"
#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "StreamHub";

// 每个客户端队列最多攒 30 帧（约 1 秒）
static constexpr size_t kClientQueueCapacityFrameCount = 30;

StreamHub::StreamHub(std::unique_ptr<AccessUnitSource> requestedSourcePtr,
                     std::function<void()> requestedRewindSource)
    : sourcePtr(std::move(requestedSourcePtr)), rewindSource(std::move(requestedRewindSource)) {}

StreamHub::~StreamHub() {
    std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex);
    stopSourceThreadLocked();
}

const AccessUnitSource &StreamHub::getSource() const {
    return *sourcePtr;
}

void StreamHub::requestKeyFrame() {
    isKeyFrameRequested = true;
}

std::shared_ptr<ClientFrameQueue> StreamHub::subscribe() {
    std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex);
    std::shared_ptr<ClientFrameQueue> queuePtr;
    size_t subscriberCount = 0;
    {
        std::lock_guard<std::mutex> subscribersLock(subscribersMutex);
        queuePtr = std::make_shared<ClientFrameQueue>(kClientQueueCapacityFrameCount, nextQueueId++);
        subscriberQueuePtrs.push_back(queuePtr);
        subscriberCount = subscriberQueuePtrs.size();
    }
    LOGI(kTag, "客户端 %d 订阅，现在 %zu 个", queuePtr->getQueueId(), subscriberCount);
    // 源线程没在跑（第一个订阅者，或者文件上次已经读完）：（重新）启动
    if (!isSourceRunning) {
        stopSourceThreadLocked(); // 上次读完自己退出的线程还没 join
        isStopRequested = false;
        isSourceRunning = true;
        sourceThread = std::thread(&StreamHub::runSourceLoop, this);
    }
    return queuePtr;
}

void StreamHub::unsubscribe(const std::shared_ptr<ClientFrameQueue> &queuePtr) {
    std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex);
    queuePtr->abort();
    size_t subscriberCount = 0;
    {
        std::lock_guard<std::mutex> subscribersLock(subscribersMutex);
        subscriberQueuePtrs.erase(std::remove(subscriberQueuePtrs.begin(), subscriberQueuePtrs.end(), queuePtr),
                                  subscriberQueuePtrs.end());
        subscriberCount = subscriberQueuePtrs.size();
    }
    LOGI(kTag, "客户端 %d 退订（因发不动丢了 %lld 帧），还剩 %zu 个", queuePtr->getQueueId(),
         static_cast<long long>(queuePtr->getDroppedFrameCount()), subscriberCount);
    if (subscriberCount == 0) {
        // join 时不能拿着 subscribersMutex：源线程分发时要拿它
        stopSourceThreadLocked();
    }
}

void StreamHub::stopSourceThreadLocked() {
    isStopRequested = true;
    if (sourceThread.joinable()) {
        sourceThread.join();
        LOGI(kTag, "源线程已停");
    }
}

void StreamHub::runSourceLoop() {
    const bool isLive = sourcePtr->isLiveSource();
    if (rewindSource) {
        rewindSource();
    }
    LOGI(kTag, "源线程启动（%s）", isLive ? "实时源" : "文件源，按帧率节流");
    FramePacer pacer;
    pacer.start();
    const int64_t startTimeUs = getNowUs();
    int64_t frameIndex = 0;
    SourceReadResult readResult = SourceReadResult::Ok;
    while (!isStopRequested) {
        if (isKeyFrameRequested.exchange(false)) {
            sourcePtr->requestKeyFrame();
        }
        if (!isLive) {
            pacer.sleepUntilFrame(frameIndex, kFramesPerSecond);
        }
        AccessUnit accessUnit;
        readResult = sourcePtr->readNextAccessUnit(accessUnit);
        if (readResult != SourceReadResult::Ok) {
            break;
        }
        if (!isLive) {
            // 文件源没有采集时刻：按“第 k 帧在 k / 30 秒”补上（四舍五入到微秒），
            // 发送端统一按采集时刻算时间戳，相邻帧正好差 3000
            accessUnit.captureTimeUs = startTimeUs + (frameIndex * 1000000 + kFramesPerSecond / 2) / kFramesPerSecond;
        }
        ++frameIndex;
        // 一帧只存一份，所有客户端共享
        const std::shared_ptr<const AccessUnit> accessUnitPtr = std::make_shared<const AccessUnit>(std::move(accessUnit));
        std::lock_guard<std::mutex> subscribersLock(subscribersMutex);
        for (const std::shared_ptr<ClientFrameQueue> &queuePtr : subscriberQueuePtrs) {
            queuePtr->pushOrDropUntilKeyFrame(accessUnitPtr);
        }
    }
    if (!isStopRequested) {
        // 源读完或出错：让所有订阅者的发送线程结束（它们会关闭各自的连接）
        LOGI(kTag, "源%s，共 %lld 帧，通知所有客户端结束", readResult == SourceReadResult::Error ? "出错" : "读完了",
             static_cast<long long>(frameIndex));
        std::lock_guard<std::mutex> subscribersLock(subscribersMutex);
        for (const std::shared_ptr<ClientFrameQueue> &queuePtr : subscriberQueuePtrs) {
            queuePtr->abort();
        }
    }
    isSourceRunning = false;
}
