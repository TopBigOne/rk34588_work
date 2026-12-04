#pragma once

#include <atomic>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "index/record_index.h"
#include "playback/decoded_frame_source.h"
#include "playback/playback_clock.h"
#include "timeline/recording_timeline.h"

struct PlaybackEngineConfig {
    int maxPresentFps = 30;                  // 送显上限：屏幕刷不了更快，超出的帧解码但不送显
    double keyFrameOnlyRateThreshold = 8.0;  // 倍速 ≥ 它就只解 I 帧
    int64_t lateDropThresholdUs = 100'000;   // 帧比时钟晚这么多就丢（解码跟不上时）
    int64_t presentOverdueUs = 250'000;      // 这么久没送显过，迟到的帧也送（不让画面一直不动）
    bool shouldUseImmediateOutput = false;   // MPP_DEC_SET_IMMEDIATE_OUT
    bool shouldExitAtEnd = false;            // 播完就退出 runPlaybackLoop（命令行用）；界面版播完等请求
};

struct PlaybackStats {
    DecodeStats decodeStats;
    int presentedFrameCount = 0;          // 交给回调的帧
    int discardedBeforeTargetCount = 0;   // seek 后、目标时间之前的帧：解了不显示
    int droppedLateCount = 0;             // 解出来已经比时钟晚太多
    int droppedByFpsCapCount = 0;         // 超过送显上限
    int gapSkipCount = 0;
    int64_t readBytes = 0;                // 从文件读出的视频包字节数（I 帧模式下 P 帧也要读出来）
    int64_t lastSeekToFirstFrameMs = -1;  // 最近一次 seek 从开始处理到交出第一帧
};

// 回放线程的主体：seek、解码、按 PlaybackClock 送显或丢弃、I 帧模式、拖动预览。
// 不依赖 Qt：画面通过回调交出去。除了 requestXxx() 和 stop()，其他函数只能在回放线程（或 runPlaybackLoop 之前）调用
class PlaybackEngine {
public:
    // 回放线程里调用；decodedFrame 只在回调期间有效，要留着就自己复制或转换（RGA）
    using FrameCallback = std::function<void(MppFrame decodedFrame, int64_t frameTimeMs)>;
    using GapCallback = std::function<void(int64_t gapStartMs, int64_t gapEndMs)>;
    using EndCallback = std::function<void()>;
    using WarningCallback = std::function<void(const std::string &warningText)>;

    explicit PlaybackEngine(PlaybackEngineConfig requestedConfig = PlaybackEngineConfig()) : config(requestedConfig) {}

    // 加载这个通道的全部录像做时间轴
    bool open(const RecordIndex &recordIndex, int channelIndex, FrameCallback requestedFrameCallback);
    void setGapCallback(GapCallback requestedGapCallback) { gapCallback = std::move(requestedGapCallback); }
    void setEndCallback(EndCallback requestedEndCallback) { endCallback = std::move(requestedEndCallback); }
    void setWarningCallback(WarningCallback requestedWarningCallback); // open 之后调用

    // 任何线程都能调用：只记下请求，回放线程处理下一帧之前取走
    void requestSeek(int64_t targetTimeMs);        // 精确：解到目标帧再显示，然后接着播
    void requestPreviewSeek(int64_t targetTimeMs); // 拖动中：只显示目标之前最近的 IDR，然后停住等下一个请求
    void requestRate(double requestedRate);
    void requestPause(bool shouldPause);
    void stop();

    void runPlaybackLoop();
    bool isLoopFinished() const { return isLoopFinishedFlag.load(); }

    const RecordingTimeline &getTimeline() const { return timeline; }
    bool shouldDecodeKeyFramesOnly(double rate) const { return rate >= config.keyFrameOnlyRateThreshold; }
    PlaybackStats getStats() const; // 回放线程 join 之后再调用

private:
    enum class SeekMode { Exact, KeyFramePreview };
    struct PendingRequest {
        bool hasSeek = false;
        int64_t seekTargetMs = 0;
        SeekMode seekMode = SeekMode::Exact;
        bool hasRate = false;
        double rate = 1.0;
        bool hasPause = false;
        bool shouldPause = false;
        bool shouldStop = false;
    };

    void storeSeekRequest(int64_t targetTimeMs, SeekMode seekMode);
    PendingRequest takePendingRequest();
    bool waitForRequest(int64_t timeoutUs); // 有新请求返回 true，超时返回 false
    void performSeek(int64_t targetTimeMs, SeekMode seekMode);
    void applyRate(double requestedRate);
    void presentFrame(MppFramePtr &framePtr, int64_t frameTimeUs);
    void dropFrame(MppFramePtr &framePtr, int &dropCounter);

    PlaybackEngineConfig config;
    RecordingTimeline timeline;
    std::unique_ptr<DecodedFrameSource> frameSourcePtr;
    PlaybackClock playbackClock;
    FrameCallback frameCallback;
    GapCallback gapCallback;
    EndCallback endCallback;
    WarningCallback warningCallback;

    std::mutex requestMutex;
    std::condition_variable requestCondition;
    PendingRequest pendingRequest;
    bool hasPendingRequest = false;

    // 下面只在回放线程里用
    bool isEnded = true;                    // 还没 seek 过、或者播完了：等请求
    bool isAwaitingFirstFrameAfterSeek = false;
    bool isHoldingPreviewFrame = false;     // 预览帧显示了，停住等下一个请求
    int64_t discardBeforeUs = INT64_MIN;    // seek 后，时间早于它的帧解了不显示
    int64_t lastDecodedFrameTimeUs = -1;    // 判断空档用
    int64_t lastPresentSteadyUs = -1;       // 超时没送显用
    int64_t lastPresentedFrameTimeUs = -1;  // 送显上限用（按帧时间算，不按实际时间：实际时间有抖动）
    int64_t seekStartSteadyUs = 0;
    PlaybackStats stats;
    std::atomic<bool> isLoopFinishedFlag{false};
};
