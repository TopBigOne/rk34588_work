#pragma once

#include <atomic>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>

#include "index/record_index.h"
#include "playback/decoded_frame_source.h"
#include "playback/playback_clock.h"
#include "timeline/recording_timeline.h"

struct PlaybackStats {
    DecodeStats decodeStats;
    int presentedFrameCount = 0;     // 交给回调的帧
    int discardedBeforeTargetCount = 0; // seek 后、目标时间之前的帧：解了不显示
    int gapSkipCount = 0;
    int64_t lastSeekToFirstFrameMs = -1; // 最近一次 seek 从收到请求到交出第一帧
};

// 回放线程的主体：seek、解码、按 PlaybackClock 送显。不依赖 Qt：画面通过回调交出去。
// 除了 requestXxx() 和 stop()，其他函数都只能在回放线程（或 runPlaybackLoop 之前）调用
class PlaybackEngine {
public:
    // 回放线程里调用；decodedFrame 只在回调期间有效，要留着就自己复制或转换（RGA）
    using FrameCallback = std::function<void(MppFrame decodedFrame, int64_t frameTimeMs)>;
    using GapCallback = std::function<void(int64_t gapStartMs, int64_t gapEndMs)>;
    using EndCallback = std::function<void()>;

    // 加载这个通道的全部录像做时间轴
    bool open(const RecordIndex &recordIndex, int channelIndex, FrameCallback requestedFrameCallback);
    void setGapCallback(GapCallback requestedGapCallback) { gapCallback = std::move(requestedGapCallback); }
    void setEndCallback(EndCallback requestedEndCallback) { endCallback = std::move(requestedEndCallback); }
    void setShouldExitAtEnd(bool requestedShouldExitAtEnd) { shouldExitAtEnd = requestedShouldExitAtEnd; }

    // 任何线程都能调用：只记下请求，回放线程处理下一帧之前取走
    void requestSeek(int64_t targetTimeMs);
    void requestRate(double requestedRate);
    void requestPause(bool shouldPause);
    void stop();

    void runPlaybackLoop();
    bool isLoopFinished() const { return isLoopFinishedFlag.load(); }

    const RecordingTimeline &getTimeline() const { return timeline; }
    PlaybackStats getStats() const; // 回放线程 join 之后再调用

private:
    struct PendingRequest {
        bool hasSeek = false;
        int64_t seekTargetMs = 0;
        bool hasRate = false;
        double rate = 1.0;
        bool hasPause = false;
        bool shouldPause = false;
        bool shouldStop = false;
    };

    PendingRequest takePendingRequest();
    bool waitForRequest(int64_t timeoutUs); // 有新请求返回 true，超时返回 false
    void performSeek(int64_t targetTimeMs);
    void presentFrame(MppFramePtr &framePtr, int64_t frameTimeUs);

    RecordingTimeline timeline;
    std::unique_ptr<DecodedFrameSource> frameSourcePtr;
    PlaybackClock playbackClock;
    FrameCallback frameCallback;
    GapCallback gapCallback;
    EndCallback endCallback;
    bool shouldExitAtEnd = false;

    std::mutex requestMutex;
    std::condition_variable requestCondition;
    PendingRequest pendingRequest;
    bool hasPendingRequest = false;

    // 下面只在回放线程里用
    bool isEnded = true;                   // 还没 seek 过、或者播完了：等请求
    bool isAwaitingFirstFrameAfterSeek = false;
    int64_t discardBeforeUs = INT64_MIN;   // seek 后，时间早于它的帧解了不显示
    int64_t lastDecodedFrameTimeUs = -1;   // 判断空档用
    int64_t seekRequestSteadyUs = 0;
    PlaybackStats stats;
    std::atomic<bool> isLoopFinishedFlag{false};
};
