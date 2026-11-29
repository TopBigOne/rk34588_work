#include "app/m2_play_across_segments.h"

#include <algorithm>
#include <cstdlib>
#include <thread>

#include "common/log.h"
#include "common/time_text.h"
#include "common/time_utils.h"
#include "playback/playback_engine.h"

static const char *const kTag = "M2";

namespace {

// 回调里统计用（只在回放线程里改，join 之后主线程再读）
struct SegmentPlayStats {
    int segmentIndex = -1;
    int frameCount = 0;
    int64_t firstFrameTimeMs = 0;
    int64_t lastFrameTimeMs = 0;
};

struct PresentTimingStats {
    int64_t lastPresentSteadyUs = -1;
    int64_t lastFrameTimeMs = 0;
    int intervalCount = 0;
    int64_t totalJitterUs = 0; // |实际送显间隔 − 帧时间间隔| 之和
    int64_t maxJitterUs = 0;
    int64_t maxJitterFrameTimeMs = 0; // 误差最大的那一帧
};

void printSegmentLine(const RecordingTimeline &timeline, const SegmentPlayStats &segmentStats) {
    if (segmentStats.segmentIndex < 0) {
        return;
    }
    LOGI(kTag, "段 %d：%s，%d 帧，首帧 %s，末帧 %s", segmentStats.segmentIndex,
         timeline.getSegments()[segmentStats.segmentIndex].filePath.c_str(), segmentStats.frameCount,
         formatMsAsLocalTimeText(segmentStats.firstFrameTimeMs).c_str(),
         formatMsAsLocalTimeText(segmentStats.lastFrameTimeMs).c_str());
}

} // namespace

int runM2PlayAcrossSegments(const std::string &databaseFilePath, int channelIndex, const char *startTimeText,
                            int maxDurationSeconds) {
    const int64_t startTimeMs = parseLocalTimeTextToMs(startTimeText);
    if (startTimeMs < 0) {
        LOGE(kTag, "时间格式不对：%s", startTimeText);
        return 1;
    }
    RecordIndex recordIndex;
    if (!recordIndex.open(databaseFilePath)) {
        return 1;
    }

    PlaybackEngineConfig engineConfig;
    engineConfig.shouldExitAtEnd = true;
    PlaybackEngine playbackEngine(engineConfig);
    SegmentPlayStats segmentStats;
    PresentTimingStats timingStats;
    int64_t largestSwitchIntervalMs = 0;
    // 第 1 步 回调：按帧时间找它属于哪一段，换段时打印“上一段末帧 → 下一段首帧”
    auto frameCallback = [&](MppFrame decodedFrame, int64_t frameTimeMs) {
        (void)decodedFrame; // 命令行版不显示
        const int64_t nowUs = getSteadyTimeUs();
        if (timingStats.lastPresentSteadyUs >= 0 && frameTimeMs - timingStats.lastFrameTimeMs < kGapToleranceMs) {
            const int64_t jitterUs = std::abs((nowUs - timingStats.lastPresentSteadyUs) -
                                              (frameTimeMs - timingStats.lastFrameTimeMs) * 1000);
            timingStats.intervalCount++;
            timingStats.totalJitterUs += jitterUs;
            if (jitterUs > timingStats.maxJitterUs) {
                timingStats.maxJitterUs = jitterUs;
                timingStats.maxJitterFrameTimeMs = frameTimeMs;
            }
        }
        timingStats.lastPresentSteadyUs = nowUs;
        timingStats.lastFrameTimeMs = frameTimeMs;

        const LocateResult locateResult = playbackEngine.getTimeline().locate(frameTimeMs);
        const int segmentIndex = locateResult.kind == LocateResult::Kind::InSegment ? locateResult.segmentIndex : -1;
        if (segmentIndex != segmentStats.segmentIndex) {
            printSegmentLine(playbackEngine.getTimeline(), segmentStats);
            if (segmentStats.segmentIndex >= 0) {
                const int64_t switchIntervalMs = frameTimeMs - segmentStats.lastFrameTimeMs;
                largestSwitchIntervalMs = std::max(largestSwitchIntervalMs, switchIntervalMs);
                LOGI(kTag, "切段：段 %d 末帧 → 段 %d 首帧，间隔 %lld ms", segmentStats.segmentIndex, segmentIndex,
                     static_cast<long long>(switchIntervalMs));
            }
            segmentStats = SegmentPlayStats();
            segmentStats.segmentIndex = segmentIndex;
            segmentStats.firstFrameTimeMs = frameTimeMs;
        }
        segmentStats.frameCount++;
        segmentStats.lastFrameTimeMs = frameTimeMs;
    };
    if (!playbackEngine.open(recordIndex, channelIndex, frameCallback)) {
        return 1;
    }
    playbackEngine.setGapCallback([](int64_t gapStartMs, int64_t gapEndMs) {
        LOGI(kTag, "空档：%s → %s，跳过 %.1f 秒", formatMsAsLocalTimeText(gapStartMs).c_str(),
             formatMsAsLocalTimeText(gapEndMs).c_str(), (gapEndMs - gapStartMs) / 1000.0);
    });

    // 第 2 步 回放线程跑起来；主线程等它播完，或者到时间叫停
    playbackEngine.requestSeek(startTimeMs);
    const int64_t playStartUs = getSteadyTimeUs();
    std::thread playbackThread([&playbackEngine] { playbackEngine.runPlaybackLoop(); });
    while (!playbackEngine.isLoopFinished() && getSteadyTimeUs() - playStartUs < maxDurationSeconds * 1000000LL) {
        sleepForUs(100000);
    }
    playbackEngine.stop();
    playbackThread.join();
    printSegmentLine(playbackEngine.getTimeline(), segmentStats);

    // 第 3 步 汇总
    const PlaybackStats stats = playbackEngine.getStats();
    LOGI(kTag, "用时 %.1f 秒：送显 %d 帧，seek 后丢弃 %d 帧，解码 %d 帧，错误帧 %d，跳过空档 %d 次，seek 到第一帧 %lld ms",
         (getSteadyTimeUs() - playStartUs) / 1e6, stats.presentedFrameCount, stats.discardedBeforeTargetCount,
         stats.decodeStats.decodedFrameCount, stats.decodeStats.errorFrameCount, stats.gapSkipCount,
         static_cast<long long>(stats.lastSeekToFirstFrameMs));
    LOGI(kTag, "送显节拍误差（实际间隔 − 帧间隔）：平均 %.2f ms，最大 %.2f ms（帧 %s）；切段间隔最大 %lld ms（含空档时是空档长度）",
         timingStats.intervalCount > 0 ? timingStats.totalJitterUs / 1000.0 / timingStats.intervalCount : 0.0,
         timingStats.maxJitterUs / 1000.0, formatMsAsLocalTimeText(timingStats.maxJitterFrameTimeMs).c_str(),
         static_cast<long long>(largestSwitchIntervalMs));
    return 0;
}
