#include "app/m3_trick_play.h"

#include <algorithm>
#include <thread>

#include "app/app_config.h"
#include "common/log.h"
#include "common/time_text.h"
#include "common/time_utils.h"
#include "playback/playback_engine.h"
#include "video/rga_color_converter.h"

static const char *const kTag = "M3";

int runM3TrickPlay(const std::string &databaseFilePath, int channelIndex, const char *startTimeText, double rate,
                   int recordingSeconds, bool shouldConvertByRga, bool shouldUseImmediateOutput) {
    const int64_t startTimeMs = parseLocalTimeTextToMs(startTimeText);
    if (startTimeMs < 0 || rate <= 0) {
        LOGE(kTag, "参数不对：开始时间 %s，倍速 %.2f", startTimeText, rate);
        return 1;
    }
    RecordIndex recordIndex;
    if (!recordIndex.open(databaseFilePath)) {
        return 1;
    }

    PlaybackEngineConfig engineConfig;
    engineConfig.maxPresentFps = kMaxPresentFps;
    engineConfig.keyFrameOnlyRateThreshold = kKeyFrameOnlyRateThreshold;
    engineConfig.shouldUseImmediateOutput = shouldUseImmediateOutput;
    engineConfig.shouldExitAtEnd = true;
    PlaybackEngine playbackEngine(engineConfig);

    // 回调（回放线程）：可选 RGA 转换，记下耗时；记下第一帧和最后一帧的时间
    int rgaFailedCount = 0;
    int64_t totalRgaUs = 0;
    int64_t maxRgaUs = 0;
    int64_t firstPresentedFrameTimeMs = -1;
    int64_t lastPresentedFrameTimeMs = -1;
    auto frameCallback = [&](MppFrame decodedFrame, int64_t frameTimeMs) {
        if (firstPresentedFrameTimeMs < 0) {
            firstPresentedFrameTimeMs = frameTimeMs;
        }
        lastPresentedFrameTimeMs = frameTimeMs;
        if (!shouldConvertByRga) {
            return;
        }
        const int64_t rgaStartUs = getSteadyTimeUs();
        RgbxPicture picture;
        if (!convertNv12FrameToRgbxByRga(decodedFrame, kM3RgaOutputWidth, kM3RgaOutputHeight, picture)) {
            rgaFailedCount++;
        }
        const int64_t rgaUs = getSteadyTimeUs() - rgaStartUs;
        totalRgaUs += rgaUs;
        maxRgaUs = std::max(maxRgaUs, rgaUs);
    };
    if (!playbackEngine.open(recordIndex, channelIndex, frameCallback)) {
        return 1;
    }

    // 回放线程跑起来：先 seek 再设倍速（I 帧模式的切换在 seek 之后才有位置可用）
    playbackEngine.requestSeek(startTimeMs);
    playbackEngine.requestRate(rate);
    const int64_t playStartUs = getSteadyTimeUs();
    const int64_t maxWallUs = static_cast<int64_t>(recordingSeconds * 1e6 / rate);
    std::thread playbackThread([&playbackEngine] { playbackEngine.runPlaybackLoop(); });
    while (!playbackEngine.isLoopFinished() && getSteadyTimeUs() - playStartUs < maxWallUs) {
        sleepForUs(20000);
    }
    playbackEngine.stop();
    playbackThread.join();
    const double wallSeconds = (getSteadyTimeUs() - playStartUs) / 1e6;

    const PlaybackStats stats = playbackEngine.getStats();
    const DecodeStats &decodeStats = stats.decodeStats;
    const double coveredRecordingSeconds =
            lastPresentedFrameTimeMs > firstPresentedFrameTimeMs
                    ? (lastPresentedFrameTimeMs - firstPresentedFrameTimeMs) / 1000.0
                    : 0.0;
    LOGI(kTag, "倍速 %.1f×%s%s：实际用时 %.2f 秒，覆盖录像 %.1f 秒（实际倍速 %.2f×）", rate,
         playbackEngine.shouldDecodeKeyFramesOnly(rate) ? "（只解 I 帧）" : "",
         shouldUseImmediateOutput ? "（IMMEDIATE_OUT）" : "", wallSeconds, coveredRecordingSeconds,
         wallSeconds > 0 ? coveredRecordingSeconds / wallSeconds : 0.0);
    LOGI(kTag, "解码 %d 帧（%.1f fps），送显 %d 帧（%.1f fps），丢弃：seek 前 %d、迟到 %d、超上限 %d，没送解码器的包 %d，错误帧 %d",
         decodeStats.decodedFrameCount, decodeStats.decodedFrameCount / wallSeconds, stats.presentedFrameCount,
         stats.presentedFrameCount / wallSeconds, stats.discardedBeforeTargetCount, stats.droppedLateCount,
         stats.droppedByFpsCapCount, decodeStats.skippedPacketCount, decodeStats.errorFrameCount);
    LOGI(kTag, "读包 %.1f MB（%.1f MB/s）", stats.readBytes / 1e6, stats.readBytes / 1e6 / wallSeconds);
    LOGI(kTag, "每帧取帧耗时（含读包、送包）平均 %.2f ms，最大 %.2f ms",
         decodeStats.decodedFrameCount > 0 ? decodeStats.totalDecodeUs / 1000.0 / decodeStats.decodedFrameCount : 0.0,
         decodeStats.maxDecodeUs / 1000.0);
    if (shouldConvertByRga) {
        LOGI(kTag, "RGA 转 %dx%d RGBX：平均 %.2f ms，最大 %.2f ms，失败 %d", kM3RgaOutputWidth, kM3RgaOutputHeight,
             stats.presentedFrameCount > 0 ? totalRgaUs / 1000.0 / stats.presentedFrameCount : 0.0, maxRgaUs / 1000.0,
             rgaFailedCount);
    }
    return 0;
}
