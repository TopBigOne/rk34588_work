#include "pipeline/rtmp_push_worker.h"

#include <utility>

#include "common/log.h"
#include "common/time_utils.h"

static const char *kTag = "RtmpPushWorker";

RtmpPushWorker::RtmpPushWorker(std::string requestedUrl, ParameterSets requestedParameterSets,
                               size_t requestedQueueCapacity, std::function<void()> requestedOnNeedKeyFrame)
    : url(std::move(requestedUrl)), parameterSets(std::move(requestedParameterSets)),
      onNeedKeyFrame(std::move(requestedOnNeedKeyFrame)), queue(requestedQueueCapacity) {}

RtmpPushWorker::~RtmpPushWorker() { stop(); }

void RtmpPushWorker::start() {
    workerThread = std::thread([this] { runLoop(); });
}

void RtmpPushWorker::stop() {
    if (isStopping.exchange(true)) {
        return;
    }
    queue.abort();
    if (workerThread.joinable()) {
        workerThread.join();
    }
    publisher.close();
    isPublisherOpen = false;
}

void RtmpPushWorker::runLoop() {
    int64_t firstPtsUs = -1;
    bool isWaitingForKeyFrame = true;
    while (!isStopping) {
        // 第 1 步 没连上就连；失败等 2 秒（每 100 ms 看一次要不要退出）
        if (!isPublisherOpen) {
            if (!publisher.open(url, parameterSets)) {
                for (int waitIndex = 0; waitIndex < 20 && !isStopping; ++waitIndex) {
                    sleepForUs(100 * 1000);
                }
                continue;
            }
            isPublisherOpen = true;
            ++connectCount;
            firstPtsUs = -1;
            isWaitingForKeyFrame = true;
            if (onNeedKeyFrame) {
                onNeedKeyFrame(); // 播放器要从 IDR 开始解：别等 GOP，马上要一个
            }
        }

        // 第 2 步 取一帧推出去
        SharedTimedAccessUnit timedUnitPtr;
        const QueuePopResult popResult = queue.pop(timedUnitPtr, 200);
        if (popResult == QueuePopResult::Aborted) {
            break;
        }
        if (popResult == QueuePopResult::Timeout) {
            continue;
        }
        if (isWaitingForKeyFrame && !timedUnitPtr->accessUnit.isKeyFrame) {
            continue;
        }
        isWaitingForKeyFrame = false;
        if (firstPtsUs < 0) {
            firstPtsUs = timedUnitPtr->ptsUs;
        }
        if (!publisher.writeAccessUnit(timedUnitPtr->accessUnit, (timedUnitPtr->ptsUs - firstPtsUs) / 1000)) {
            LOGW(kTag, "推流断了，2 秒后重连");
            publisher.close();
            isPublisherOpen = false;
            continue;
        }
        ++sentFrameCount;
    }
}
