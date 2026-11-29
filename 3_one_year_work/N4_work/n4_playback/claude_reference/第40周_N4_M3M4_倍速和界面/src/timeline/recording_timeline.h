#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "index/record_index.h"

// 两段之间的间隔超过这么多才算空档。N3 连续录像相邻两段首尾差在 ±33 ms 内（N3 第 13 周实测）
inline constexpr int64_t kGapToleranceMs = 500;

struct RecordingSegment { // 时间轴上的一段（来自 RecordingEntry），[startTimeMs, endTimeMs)
    int64_t recordingId = 0;
    int64_t startTimeMs = 0; // 段首帧的墙上时间（Unix 毫秒）
    int64_t endTimeMs = 0;
    std::string filePath;
};

struct LocateResult {
    enum class Kind {
        InSegment,        // 目标落在某段里
        InGap,            // 落在空档里，或者在第一段之前：segmentIndex 是后面那一段
        AfterLastSegment, // 在最后一段之后
        NoRecording,      // 这个通道一段录像都没有
    };
    Kind kind = Kind::NoRecording;
    int segmentIndex = -1;
    int64_t offsetInFileUs = 0; // InSegment 时：目标时间 − 段的 startTimeMs，换成微秒（N3 约定文件内 PTS 从 0 开始）
};

const char *getLocateKindName(LocateResult::Kind kind);

class RecordingTimeline {
public:
    // 查索引，把一个通道 [rangeStartMs, rangeEndMs) 里的段排成时间轴
    bool load(const RecordIndex &recordIndex, int channelIndex, int64_t rangeStartMs, int64_t rangeEndMs);
    // 直接用记录建时间轴（selftest 用假数据）。还在录的段（endTimeMs = kUnfinishedEndTimeMs）结束时间按
    // 下一段开头算，最后一段按 unfinishedEndTimeMs 算
    void loadFromEntries(std::vector<RecordingEntry> entries, int64_t unfinishedEndTimeMs);

    LocateResult locate(int64_t targetTimeMs) const;
    const std::vector<RecordingSegment> &getSegments() const { return segments; }
    std::vector<std::pair<int64_t, int64_t>> listGaps() const; // 空档 [开始, 结束)，毫秒；只算段与段之间
    bool isEmpty() const { return segments.empty(); }

private:
    std::vector<RecordingSegment> segments; // 按 startTimeMs 排好，互不重叠
};
