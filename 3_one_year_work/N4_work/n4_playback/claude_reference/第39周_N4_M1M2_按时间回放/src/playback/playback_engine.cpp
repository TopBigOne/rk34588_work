#include "playback/playback_engine.h"

#include <chrono>
#include <climits>

#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "PlaybackEngine";

bool PlaybackEngine::open(const RecordIndex &recordIndex, int channelIndex, FrameCallback requestedFrameCallback) {
    if (!timeline.load(recordIndex, channelIndex, 0, INT64_MAX)) {
        return false;
    }
    frameSourcePtr = std::make_unique<DecodedFrameSource>(timeline);
    frameCallback = std::move(requestedFrameCallback);
    return true;
}

void PlaybackEngine::requestSeek(int64_t targetTimeMs) {
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        pendingRequest.hasSeek = true;
        pendingRequest.seekTargetMs = targetTimeMs;
        hasPendingRequest = true;
    }
    requestCondition.notify_one();
}

void PlaybackEngine::requestRate(double requestedRate) {
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        pendingRequest.hasRate = true;
        pendingRequest.rate = requestedRate;
        hasPendingRequest = true;
    }
    requestCondition.notify_one();
}

void PlaybackEngine::requestPause(bool shouldPause) {
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        pendingRequest.hasPause = true;
        pendingRequest.shouldPause = shouldPause;
        hasPendingRequest = true;
    }
    requestCondition.notify_one();
}

void PlaybackEngine::stop() {
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        pendingRequest.shouldStop = true;
        hasPendingRequest = true;
    }
    requestCondition.notify_one();
}

PlaybackEngine::PendingRequest PlaybackEngine::takePendingRequest() {
    std::lock_guard<std::mutex> lock(requestMutex);
    PendingRequest takenRequest = pendingRequest;
    pendingRequest = PendingRequest();
    pendingRequest.shouldStop = takenRequest.shouldStop; // stop 一直有效
    hasPendingRequest = false;
    return takenRequest;
}

bool PlaybackEngine::waitForRequest(int64_t timeoutUs) {
    std::unique_lock<std::mutex> lock(requestMutex);
    if (timeoutUs == INT64_MAX) {
        requestCondition.wait(lock, [this] { return hasPendingRequest; });
        return true;
    }
    return requestCondition.wait_for(lock, std::chrono::microseconds(timeoutUs), [this] { return hasPendingRequest; });
}

PlaybackStats PlaybackEngine::getStats() const {
    PlaybackStats statsCopy = stats;
    if (frameSourcePtr) {
        statsCopy.decodeStats = frameSourcePtr->getStats();
    }
    return statsCopy;
}

void PlaybackEngine::performSeek(int64_t targetTimeMs) {
    seekRequestSteadyUs = getSteadyTimeUs();
    const LocateResult locateResult = frameSourcePtr->seekTo(targetTimeMs);
    const int currentSegmentIndex = frameSourcePtr->getSegmentReader().getCurrentSegmentIndex();
    LOGI(kTag, "seek %lld：%s，段 %d，文件内偏移 %.3f 秒，打开 + seek %.1f ms", static_cast<long long>(targetTimeMs),
         getLocateKindName(locateResult.kind), currentSegmentIndex, locateResult.offsetInFileUs / 1e6,
         frameSourcePtr->getSegmentReader().getLastOpenAndSeekMs());

    lastDecodedFrameTimeUs = -1;
    isAwaitingFirstFrameAfterSeek = true;
    if (currentSegmentIndex < 0) { // 最后一段之后、没有录像、后面的段都打不开
        isEnded = true;
        if (endCallback) {
            endCallback();
        }
        return;
    }
    isEnded = false;
    if (locateResult.kind == LocateResult::Kind::InSegment) {
        discardBeforeUs = targetTimeMs * 1000; // 解到目标帧（第一个时间 ≥ 目标的帧）才显示
    } else {
        // 在空档里（或者第一段之前）：从后面那一段开头播
        discardBeforeUs = INT64_MIN;
        const int64_t nextStartMs = timeline.getSegments()[currentSegmentIndex].startTimeMs;
        LOGI(kTag, "目标在空档里，跳到 %lld（跳过 %.1f 秒）", static_cast<long long>(nextStartMs),
             (nextStartMs - targetTimeMs) / 1000.0);
        if (gapCallback) {
            gapCallback(targetTimeMs, nextStartMs);
        }
    }
}

void PlaybackEngine::presentFrame(MppFramePtr &framePtr, int64_t frameTimeUs) {
    if (frameCallback) {
        frameCallback(framePtr.get(), frameTimeUs / 1000);
    }
    stats.presentedFrameCount++;
    framePtr.reset(); // buffer 还给解码器内存池
}

void PlaybackEngine::runPlaybackLoop() {
    MppFramePtr heldFramePtr; // 解出来、还没到显示时间的帧
    int64_t heldFrameTimeUs = 0;

    while (true) {
        // 第 1 步 处理 UI 线程的请求
        const PendingRequest request = takePendingRequest();
        if (request.shouldStop) {
            break;
        }
        if (request.hasPause) {
            playbackClock.setPaused(request.shouldPause);
        }
        if (request.hasRate) {
            playbackClock.setRate(request.rate);
            LOGI(kTag, "倍速 %.1f×", request.rate);
        }
        if (request.hasSeek) {
            heldFramePtr.reset();
            performSeek(request.seekTargetMs);
        }

        // 第 2 步 播完了 / 暂停了（seek 后的第一帧暂停时也要显示，所以除外）：等下一个请求
        if (isEnded) {
            if (shouldExitAtEnd) {
                break;
            }
            waitForRequest(INT64_MAX);
            continue;
        }
        if (playbackClock.isPaused() && !isAwaitingFirstFrameAfterSeek) {
            waitForRequest(INT64_MAX);
            continue;
        }

        // 第 3 步 手里没有帧就解一帧
        if (!heldFramePtr) {
            const DecodeResult decodeResult = frameSourcePtr->decodeNextFrame(heldFramePtr, heldFrameTimeUs);
            if (decodeResult != DecodeResult::Frame) {
                if (decodeResult == DecodeResult::Error) {
                    LOGE(kTag, "解码出错，停止回放");
                }
                LOGI(kTag, "播完了");
                isEnded = true;
                if (endCallback) {
                    endCallback();
                }
                continue;
            }
            // 和上一帧之间隔了一个空档（下一段不连续）：时钟跳过去，不傻等
            if (lastDecodedFrameTimeUs >= 0 && heldFrameTimeUs - lastDecodedFrameTimeUs > kGapToleranceMs * 1000) {
                LOGI(kTag, "跳过空档 %.1f 秒", (heldFrameTimeUs - lastDecodedFrameTimeUs) / 1e6);
                stats.gapSkipCount++;
                playbackClock.jumpToUs(heldFrameTimeUs);
                if (gapCallback) {
                    gapCallback(lastDecodedFrameTimeUs / 1000, heldFrameTimeUs / 1000);
                }
            }
            lastDecodedFrameTimeUs = heldFrameTimeUs;
            if (heldFrameTimeUs < discardBeforeUs) {
                stats.discardedBeforeTargetCount++;
                heldFramePtr.reset();
                continue;
            }
        }

        // 第 4 步 seek 后的第一帧：马上显示，时钟从这一帧开始走
        if (isAwaitingFirstFrameAfterSeek) {
            isAwaitingFirstFrameAfterSeek = false;
            discardBeforeUs = INT64_MIN;
            playbackClock.jumpToUs(heldFrameTimeUs);
            stats.lastSeekToFirstFrameMs = (getSteadyTimeUs() - seekRequestSteadyUs) / 1000;
            presentFrame(heldFramePtr, heldFrameTimeUs);
            continue;
        }

        // 第 5 步 还没到显示时间就睡；睡的时候来了请求就先回去处理（帧留着）
        const int64_t waitUs = playbackClock.computeWaitUs(heldFrameTimeUs);
        if (waitUs > 0) {
            waitForRequest(waitUs);
            continue;
        }
        presentFrame(heldFramePtr, heldFrameTimeUs);
    }
    isLoopFinishedFlag.store(true);
}
