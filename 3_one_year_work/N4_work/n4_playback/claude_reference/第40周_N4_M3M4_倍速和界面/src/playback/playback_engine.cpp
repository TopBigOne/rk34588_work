#include "playback/playback_engine.h"

#include <chrono>

#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "PlaybackEngine";

bool PlaybackEngine::open(const RecordIndex &recordIndex, int channelIndex, FrameCallback requestedFrameCallback) {
    if (!timeline.load(recordIndex, channelIndex, 0, INT64_MAX)) {
        return false;
    }
    frameSourcePtr = std::make_unique<DecodedFrameSource>(timeline);
    frameSourcePtr->setShouldUseImmediateOutput(config.shouldUseImmediateOutput);
    frameCallback = std::move(requestedFrameCallback);
    return true;
}

void PlaybackEngine::setWarningCallback(WarningCallback requestedWarningCallback) {
    warningCallback = std::move(requestedWarningCallback);
    if (frameSourcePtr) {
        frameSourcePtr->getSegmentReader().setSkipCallback([this](int segmentIndex, const std::string &reason) {
            (void)segmentIndex;
            if (warningCallback) {
                warningCallback(reason + "，已跳过");
            }
        });
    }
}

void PlaybackEngine::storeSeekRequest(int64_t targetTimeMs, SeekMode seekMode) {
    {
        std::lock_guard<std::mutex> lock(requestMutex);
        pendingRequest.hasSeek = true; // 拖动时请求来得很快：只留最新的一个
        pendingRequest.seekTargetMs = targetTimeMs;
        pendingRequest.seekMode = seekMode;
        hasPendingRequest = true;
    }
    requestCondition.notify_one();
}

void PlaybackEngine::requestSeek(int64_t targetTimeMs) { storeSeekRequest(targetTimeMs, SeekMode::Exact); }

void PlaybackEngine::requestPreviewSeek(int64_t targetTimeMs) {
    storeSeekRequest(targetTimeMs, SeekMode::KeyFramePreview);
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
        statsCopy.readBytes = frameSourcePtr->getSegmentReader().getReadBytes();
    }
    return statsCopy;
}

void PlaybackEngine::performSeek(int64_t targetTimeMs, SeekMode seekMode) {
    seekStartSteadyUs = getSteadyTimeUs();
    const LocateResult locateResult = frameSourcePtr->seekTo(targetTimeMs);
    const int currentSegmentIndex = frameSourcePtr->getSegmentReader().getCurrentSegmentIndex();
    LOGD(kTag, "seek %lld（%s）：%s，段 %d，文件内偏移 %.3f 秒，打开 + seek %.1f ms",
         static_cast<long long>(targetTimeMs), seekMode == SeekMode::Exact ? "精确" : "预览",
         getLocateKindName(locateResult.kind), currentSegmentIndex, locateResult.offsetInFileUs / 1e6,
         frameSourcePtr->getSegmentReader().getLastOpenAndSeekMs());

    lastDecodedFrameTimeUs = -1;
    lastPresentedFrameTimeUs = -1;
    isAwaitingFirstFrameAfterSeek = true;
    isHoldingPreviewFrame = false;
    if (currentSegmentIndex < 0) { // 最后一段之后、没有录像、后面的段都打不开
        isEnded = true;
        if (endCallback) {
            endCallback();
        }
        return;
    }
    isEnded = false;
    // 精确 seek 解到目标帧才显示；预览和 I 帧模式直接显示 seek 落到的那个 IDR（不晚于目标）
    const bool shouldDecodeToTarget = seekMode == SeekMode::Exact && !frameSourcePtr->isDecodingKeyFramesOnly() &&
                                      locateResult.kind == LocateResult::Kind::InSegment;
    discardBeforeUs = shouldDecodeToTarget ? targetTimeMs * 1000 : INT64_MIN;
    if (seekMode == SeekMode::KeyFramePreview) {
        isHoldingPreviewFrame = true; // 显示完第一帧就停住
    }
    if (locateResult.kind == LocateResult::Kind::InGap) {
        const int64_t nextStartMs = timeline.getSegments()[currentSegmentIndex].startTimeMs;
        LOGI(kTag, "目标在空档里，跳到 %lld（跳过 %.1f 秒）", static_cast<long long>(nextStartMs),
             (nextStartMs - targetTimeMs) / 1000.0);
        if (gapCallback) {
            gapCallback(targetTimeMs, nextStartMs);
        }
    }
}

void PlaybackEngine::applyRate(double requestedRate) {
    const bool wasKeyFramesOnly = frameSourcePtr->isDecodingKeyFramesOnly();
    playbackClock.setRate(requestedRate);
    const bool willBeKeyFramesOnly = shouldDecodeKeyFramesOnly(requestedRate);
    LOGI(kTag, "倍速 %.1f×%s", requestedRate, willBeKeyFramesOnly ? "（只解 I 帧）" : "");
    if (wasKeyFramesOnly == willBeKeyFramesOnly) {
        return;
    }
    // 进出 I 帧模式：解码器里的参考帧和正在等的帧都不能用了，从当前位置重新 seek（计划 M3：进出时 reset）
    frameSourcePtr->setShouldDecodeKeyFramesOnly(willBeKeyFramesOnly);
    if (!isEnded) {
        performSeek(playbackClock.getPositionMs(), SeekMode::Exact);
    }
}

void PlaybackEngine::presentFrame(MppFramePtr &framePtr, int64_t frameTimeUs) {
    if (frameCallback) {
        frameCallback(framePtr.get(), frameTimeUs / 1000);
    }
    stats.presentedFrameCount++;
    lastPresentSteadyUs = getSteadyTimeUs();
    lastPresentedFrameTimeUs = frameTimeUs;
    framePtr.reset(); // buffer 还给解码器内存池
}

void PlaybackEngine::dropFrame(MppFramePtr &framePtr, int &dropCounter) {
    dropCounter++;
    framePtr.reset();
}

void PlaybackEngine::runPlaybackLoop() {
    MppFramePtr heldFramePtr; // 解出来、还没到显示时间的帧
    int64_t heldFrameTimeUs = 0;
    const int64_t minPresentIntervalUs = config.maxPresentFps > 0 ? 1'000'000 / config.maxPresentFps : 0;

    while (true) {
        // 第 1 步 处理 UI 线程的请求。先 seek 再改倍速：seek 之后的位置才是新倍速的起点
        const PendingRequest request = takePendingRequest();
        if (request.shouldStop) {
            break;
        }
        if (request.hasPause) {
            playbackClock.setPaused(request.shouldPause);
        }
        if (request.hasSeek) {
            heldFramePtr.reset();
            performSeek(request.seekTargetMs, request.seekMode);
        }
        if (request.hasRate) {
            const bool isRestartNeeded = shouldDecodeKeyFramesOnly(request.rate) != frameSourcePtr->isDecodingKeyFramesOnly();
            if (isRestartNeeded) {
                heldFramePtr.reset();
            }
            applyRate(request.rate);
        }

        // 第 2 步 播完了 / 暂停了 / 预览帧停住了（seek 后的第一帧总要显示，所以除外）：等下一个请求
        if (isEnded) {
            if (config.shouldExitAtEnd) {
                break;
            }
            waitForRequest(INT64_MAX);
            continue;
        }
        if (!isAwaitingFirstFrameAfterSeek && (playbackClock.isPaused() || isHoldingPreviewFrame)) {
            waitForRequest(INT64_MAX);
            continue;
        }

        // 第 3 步 手里没有帧就解一帧
        if (!heldFramePtr) {
            const DecodeResult decodeResult = frameSourcePtr->decodeNextFrame(heldFramePtr, heldFrameTimeUs);
            if (decodeResult != DecodeResult::Frame) {
                if (decodeResult == DecodeResult::Error) {
                    LOGE(kTag, "解码出错，停止回放");
                    if (warningCallback) {
                        warningCallback("解码出错，回放停止");
                    }
                }
                LOGI(kTag, "播完了");
                isEnded = true;
                if (endCallback) {
                    endCallback();
                }
                continue;
            }
            // 和上一帧之间隔了一个空档：时钟跳过去，不傻等。I 帧模式下两帧本来就隔 1～2 秒，阈值放宽到 3 秒
            const int64_t gapThresholdUs =
                    frameSourcePtr->isDecodingKeyFramesOnly() ? 3'000'000 : kGapToleranceMs * 1000;
            if (lastDecodedFrameTimeUs >= 0 && heldFrameTimeUs - lastDecodedFrameTimeUs > gapThresholdUs) {
                LOGI(kTag, "跳过空档 %.1f 秒", (heldFrameTimeUs - lastDecodedFrameTimeUs) / 1e6);
                stats.gapSkipCount++;
                playbackClock.jumpToUs(heldFrameTimeUs);
                if (gapCallback) {
                    gapCallback(lastDecodedFrameTimeUs / 1000, heldFrameTimeUs / 1000);
                }
            }
            if (lastDecodedFrameTimeUs >= 0 && heldFrameTimeUs < lastDecodedFrameTimeUs) {
                lastPresentedFrameTimeUs = -1; // 不该发生（时间倒退）；防止送显上限一直丢
            }
            lastDecodedFrameTimeUs = heldFrameTimeUs;
            if (heldFrameTimeUs < discardBeforeUs) {
                dropFrame(heldFramePtr, stats.discardedBeforeTargetCount);
                continue;
            }
        }

        // 第 4 步 seek 后的第一帧：马上显示，时钟从这一帧开始走
        if (isAwaitingFirstFrameAfterSeek) {
            isAwaitingFirstFrameAfterSeek = false;
            discardBeforeUs = INT64_MIN;
            playbackClock.jumpToUs(heldFrameTimeUs);
            stats.lastSeekToFirstFrameMs = (getSteadyTimeUs() - seekStartSteadyUs) / 1000;
            presentFrame(heldFramePtr, heldFrameTimeUs);
            continue;
        }

        // 第 5 步 还没到显示时间就睡；睡的时候来了请求就先回去处理（帧留着）
        const int64_t waitUs = playbackClock.computeWaitUs(heldFrameTimeUs);
        if (waitUs > 0) {
            waitForRequest(waitUs);
            continue;
        }

        // 第 6 步 到时间了：送显还是丢
        const int64_t nowUs = getSteadyTimeUs();
        const bool isPresentOverdue = lastPresentSteadyUs < 0 || nowUs - lastPresentSteadyUs >= config.presentOverdueUs;
        const int64_t lateUs = playbackClock.getPositionUs() - heldFrameTimeUs;
        if (!frameSourcePtr->isDecodingKeyFramesOnly() && lateUs > config.lateDropThresholdUs && !isPresentOverdue) {
            dropFrame(heldFramePtr, stats.droppedLateCount); // 解码跟不上时钟了
            continue;
        }
        // 送显上限：和上一个送显帧的帧时间差 < 倍速 × (1/上限) 就丢。× 0.9 留余量：1× 时 29.97 fps 的帧不会被 30 fps 上限误丢
        const int64_t minFrameTimeStepUs =
                static_cast<int64_t>(minPresentIntervalUs * playbackClock.getRate() * 0.9);
        if (heldFrameTimeUs - lastPresentedFrameTimeUs < minFrameTimeStepUs && !isPresentOverdue) {
            dropFrame(heldFramePtr, stats.droppedByFpsCapCount); // 2×、4×：一秒 60、120 帧，屏幕只要 30 帧
            continue;
        }
        presentFrame(heldFramePtr, heldFrameTimeUs);
    }
    isLoopFinishedFlag.store(true);
}
