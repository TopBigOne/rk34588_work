#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>

#include "common/file_ptr.h"
#include "mux/ts_muxer.h"
#include "pipeline/timed_access_unit.h"

// 按 IDR 切 TS 分片 + 滚动更新 live.m3u8（不写 #EXT-X-ENDLIST = 直播）+ 删窗口外的旧分片
class HlsSegmenter {
public:
    bool open(const std::string &requestedOutputDirectory, const ParameterSets &parameterSets,
              int requestedTargetDurationMs, int requestedWindowSegmentCount);
    // 关键帧且当前分片已够 targetDurationMs → 关掉当前分片、开新分片。分片总是从关键帧开始
    bool writeAccessUnit(const TimedAccessUnit &timedUnit);
    void close(); // 收尾最后一个分片（写进列表），仍不加 ENDLIST

    int getFinishedSegmentCount() const { return finishedSegmentCount; }

private:
    struct SegmentInfo {
        int64_t sequenceNumber = 0;
        int64_t durationUs = 0;
        int64_t boardWallClockMs = 0; // 分片第一帧的板子墙上时间 → #EXT-X-PROGRAM-DATE-TIME（网页算延迟用）
    };

    bool startSegment(const TimedAccessUnit &firstUnit);
    bool finishCurrentSegment(int64_t endPtsUs); // 关文件、更新 m3u8、删旧分片
    bool rewritePlaylist();                      // 写 live.m3u8.tmp → rename
    std::string getSegmentPath(int64_t sequenceNumber) const;

    std::string outputDirectory;
    std::unique_ptr<TsMuxer> muxerPtr;
    int64_t targetDurationUs = 0;
    int windowSegmentCount = 0;
    FilePtr segmentFilePtr;
    SegmentInfo currentSegment;
    int64_t currentSegmentStartPtsUs = 0;
    bool hasReceivedAnyUnit = false;
    int64_t lastPtsUs = 0;
    int64_t lastFrameDurationUs = 0;
    int64_t nextSequenceNumber = 0;
    std::deque<SegmentInfo> playlistSegments; // 在 m3u8 里的那几个
    int finishedSegmentCount = 0;
};
