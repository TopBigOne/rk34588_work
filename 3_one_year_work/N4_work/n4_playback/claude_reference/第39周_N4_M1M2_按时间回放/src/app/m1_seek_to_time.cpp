#include "app/m1_seek_to_time.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <filesystem>
#include <random>
#include <vector>

#include "app/app_config.h"
#include "common/log.h"
#include "common/mpp_utils.h"
#include "common/time_text.h"
#include "common/time_utils.h"
#include "playback/decoded_frame_source.h"
#include "timeline/recording_timeline.h"
#include "timeline/recording_timeline_selftest.h"

static const char *const kTag = "M1";

// 来源：1_base_work/day8_qt_player/src/app/m1_decode_video_to_nv12.cpp 的 writeCompactNv12（去掉 stride 填充）
static bool writeCompactNv12(MppFrame frame, FILE *outputFile) {
    MppBuffer frameBuffer = mpp_frame_get_buffer(frame);
    const uint8_t *bufferStart = static_cast<const uint8_t *>(mpp_buffer_get_ptr(frameBuffer));
    const size_t width = mpp_frame_get_width(frame);
    const size_t height = mpp_frame_get_height(frame);
    const size_t horStride = mpp_frame_get_hor_stride(frame);
    const size_t verStride = mpp_frame_get_ver_stride(frame);
    const uint8_t *yPlane = bufferStart;
    const uint8_t *uvPlane = bufferStart + horStride * verStride;
    for (size_t rowIndex = 0; rowIndex < height; rowIndex++) {
        if (fwrite(yPlane + rowIndex * horStride, 1, width, outputFile) != width) {
            return false;
        }
    }
    for (size_t rowIndex = 0; rowIndex < height / 2; rowIndex++) {
        if (fwrite(uvPlane + rowIndex * horStride, 1, width, outputFile) != width) {
            return false;
        }
    }
    return true;
}

static bool loadTimeline(const std::string &databaseFilePath, int channelIndex, RecordIndex &recordIndex,
                         RecordingTimeline &timeline) {
    if (!recordIndex.open(databaseFilePath)) {
        return false;
    }
    return timeline.load(recordIndex, channelIndex, 0, INT64_MAX);
}

int runListRecordings(const std::string &databaseFilePath, int channelIndex) {
    RecordIndex recordIndex;
    RecordingTimeline timeline;
    if (!loadTimeline(databaseFilePath, channelIndex, recordIndex, timeline)) {
        return 1;
    }
    const auto &segments = timeline.getSegments();
    for (size_t segmentIndex = 0; segmentIndex < segments.size(); segmentIndex++) {
        const RecordingSegment &segment = segments[segmentIndex];
        LOGI(kTag, "段 %zu：%s → %s（%lld～%lld，%.1f 秒）%s", segmentIndex,
             formatMsAsLocalTimeText(segment.startTimeMs).c_str(), formatMsAsLocalTimeText(segment.endTimeMs).c_str(),
             static_cast<long long>(segment.startTimeMs), static_cast<long long>(segment.endTimeMs),
             (segment.endTimeMs - segment.startTimeMs) / 1000.0, segment.filePath.c_str());
    }
    for (const auto &[gapStartMs, gapEndMs] : timeline.listGaps()) {
        LOGI(kTag, "空档：%s → %s（%.1f 秒）", formatMsAsLocalTimeText(gapStartMs).c_str(),
             formatMsAsLocalTimeText(gapEndMs).c_str(), (gapEndMs - gapStartMs) / 1000.0);
    }
    return 0;
}

// 在所有段里均匀随机挑时间点（固定种子，每次跑挑的点一样，方便对比）
static std::vector<int64_t> pickRandomTimesInSegments(const RecordingTimeline &timeline, int pointCount) {
    std::vector<int64_t> targetTimesMs;
    int64_t totalDurationMs = 0;
    for (const RecordingSegment &segment : timeline.getSegments()) {
        totalDurationMs += segment.endTimeMs - segment.startTimeMs;
    }
    if (totalDurationMs <= 0) {
        return targetTimesMs;
    }
    std::mt19937_64 randomEngine(20271);
    std::uniform_int_distribution<int64_t> distribution(0, totalDurationMs - 1);
    for (int pointIndex = 0; pointIndex < pointCount; pointIndex++) {
        int64_t remainingMs = distribution(randomEngine);
        for (const RecordingSegment &segment : timeline.getSegments()) {
            const int64_t segmentDurationMs = segment.endTimeMs - segment.startTimeMs;
            if (remainingMs < segmentDurationMs) {
                targetTimesMs.push_back(segment.startTimeMs + remainingMs);
                break;
            }
            remainingMs -= segmentDurationMs;
        }
    }
    std::sort(targetTimesMs.begin(), targetTimesMs.end());
    return targetTimesMs;
}

int runM1SeekToTime(const std::string &databaseFilePath, int channelIndex, const char *timeText) {
    RecordIndex recordIndex;
    RecordingTimeline timeline;
    if (!loadTimeline(databaseFilePath, channelIndex, recordIndex, timeline)) {
        return 1;
    }
    std::vector<int64_t> targetTimesMs;
    if (std::string(timeText) == "random") {
        targetTimesMs = pickRandomTimesInSegments(timeline, kM1RandomPointCount);
    } else {
        const int64_t targetTimeMs = parseLocalTimeTextToMs(timeText);
        if (targetTimeMs < 0) {
            LOGE(kTag, "时间格式不对：%s（要 \"2027-08-16 14:05:30\" 或 Unix 毫秒）", timeText);
            return 1;
        }
        targetTimesMs.push_back(targetTimeMs);
    }
    if (targetTimesMs.empty()) {
        LOGE(kTag, "通道 %d 没有录像", channelIndex);
        return 1;
    }
    std::error_code createError;
    std::filesystem::create_directories(kOutputDir, createError);

    DecodedFrameSource frameSource(timeline);
    int64_t maxFrameDiffMs = 0;
    int64_t maxKeyFrameDistanceMs = 0;
    LOGI(kTag, "请求时间 | 实际帧时间 | 差值 ms | IDR 离目标 ms | 打开+seek ms | 到目标帧 ms | 丢弃帧 | 文件 偏移秒");
    for (const int64_t targetTimeMs : targetTimesMs) {
        // 第 1 步 定位 + seek
        const int64_t seekStartUs = getSteadyTimeUs();
        const LocateResult locateResult = frameSource.seekTo(targetTimeMs);
        const int segmentIndex = frameSource.getSegmentReader().getCurrentSegmentIndex();
        if (segmentIndex < 0) {
            LOGW(kTag, "%s：%s，没有可播的段", formatMsAsLocalTimeText(targetTimeMs).c_str(),
                 getLocateKindName(locateResult.kind));
            continue;
        }
        if (locateResult.kind != LocateResult::Kind::InSegment) {
            LOGW(kTag, "%s 在空档里，显示后面那一段的第一帧", formatMsAsLocalTimeText(targetTimeMs).c_str());
        }

        // 第 2 步 解到目标帧：第一个时间 ≥ 目标的帧。之前的帧解了就扔（和 ffmpeg -ss 放在 -i 前面时一样）
        MppFramePtr framePtr;
        int64_t frameTimeUs = 0;
        int discardedFrameCount = 0;
        bool hasTargetFrame = false;
        while (frameSource.decodeNextFrame(framePtr, frameTimeUs) == DecodeResult::Frame) {
            if (frameTimeUs >= targetTimeMs * 1000) {
                hasTargetFrame = true;
                break;
            }
            discardedFrameCount++;
            framePtr.reset();
        }
        const double seekToFrameMs = (getSteadyTimeUs() - seekStartUs) / 1000.0;
        if (!hasTargetFrame) {
            LOGW(kTag, "%s：解到段尾也没到目标时间", formatMsAsLocalTimeText(targetTimeMs).c_str());
            continue;
        }

        // 第 3 步 存成 NV12，打印一行
        const std::string outputPath = std::string(kOutputDir) + "/seek_" + std::to_string(targetTimeMs) + ".nv12";
        FilePtr outputFilePtr(std::fopen(outputPath.c_str(), "wb"));
        if (!outputFilePtr || !writeCompactNv12(framePtr.get(), outputFilePtr.get())) {
            LOGE(kTag, "写 %s 失败", outputPath.c_str());
        }
        // 帧可能已经属于下一段（目标在段尾最后几十毫秒），按帧时间重新定位它所在的段
        const LocateResult frameLocateResult = timeline.locate(frameTimeUs / 1000);
        const int frameSegmentIndex =
                frameLocateResult.kind == LocateResult::Kind::InSegment ? frameLocateResult.segmentIndex : segmentIndex;
        const RecordingSegment &segment = timeline.getSegments()[frameSegmentIndex];
        const int64_t frameDiffMs = frameTimeUs / 1000 - targetTimeMs;
        const int64_t keyFrameDistanceMs =
                locateResult.kind == LocateResult::Kind::InSegment
                        ? targetTimeMs - frameSource.getFirstPacketTimeUsAfterSeek() / 1000
                        : 0;
        maxFrameDiffMs = std::max(maxFrameDiffMs, frameDiffMs);
        maxKeyFrameDistanceMs = std::max(maxKeyFrameDistanceMs, keyFrameDistanceMs);
        const double frameOffsetInFileSeconds = (frameTimeUs - segment.startTimeMs * 1000) / 1e6;
        LOGI(kTag, "%s | %s | %lld | %lld | %.1f | %.1f | %d | %s %.3f", formatMsAsLocalTimeText(targetTimeMs).c_str(),
             formatMsAsLocalTimeText(frameTimeUs / 1000).c_str(), static_cast<long long>(frameDiffMs),
             static_cast<long long>(keyFrameDistanceMs), frameSource.getSegmentReader().getLastOpenAndSeekMs(),
             seekToFrameMs, discardedFrameCount, segment.filePath.c_str(), frameOffsetInFileSeconds);
        // 对照：ffmpeg 软解同一帧（-ss 放在 -i 前面 = 解到第一个时间 ≥ 偏移的帧）
        LOGD(kTag, "  对照：ffmpeg -v error -ss %.6f -i %s -frames:v 1 -pix_fmt nv12 -f rawvideo ref.nv12",
             frameOffsetInFileSeconds, std::filesystem::path(segment.filePath).filename().c_str());
    }
    LOGI(kTag, "%zu 个点：差值最大 %lld ms（期望 < 33），IDR 离目标最大 %lld ms（期望 ≤ 2000），解码帧 %d，错误帧 %d",
         targetTimesMs.size(), static_cast<long long>(maxFrameDiffMs), static_cast<long long>(maxKeyFrameDistanceMs),
         frameSource.getStats().decodedFrameCount, frameSource.getStats().errorFrameCount);
    return 0;
}

int runM1Selftest() { return runRecordingTimelineSelftest() == 0 ? 0 : 1; }
