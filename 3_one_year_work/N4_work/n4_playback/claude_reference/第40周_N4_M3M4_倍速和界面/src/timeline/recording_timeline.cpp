#include "timeline/recording_timeline.h"

#include <algorithm>

#include "common/log.h"

static const char *const kTag = "RecordingTimeline";

const char *getLocateKindName(LocateResult::Kind kind) {
    switch (kind) {
    case LocateResult::Kind::InSegment:
        return "InSegment";
    case LocateResult::Kind::InGap:
        return "InGap";
    case LocateResult::Kind::AfterLastSegment:
        return "AfterLastSegment";
    case LocateResult::Kind::NoRecording:
        return "NoRecording";
    }
    return "?";
}

bool RecordingTimeline::load(const RecordIndex &recordIndex, int channelIndex, int64_t rangeStartMs,
                             int64_t rangeEndMs) {
    if (!recordIndex.isOpen()) {
        LOGE(kTag, "索引没打开");
        return false;
    }
    loadFromEntries(recordIndex.queryOverlapping(channelIndex, rangeStartMs, rangeEndMs), rangeEndMs);
    LOGI(kTag, "通道 %d：%zu 段，%zu 个空档", channelIndex, segments.size(), listGaps().size());
    return true;
}

void RecordingTimeline::loadFromEntries(std::vector<RecordingEntry> entries, int64_t unfinishedEndTimeMs) {
    segments.clear();
    // SQL 已经按 start_time_ms 排过；selftest 的假数据不一定，这里再排一次
    std::sort(entries.begin(), entries.end(),
              [](const RecordingEntry &left, const RecordingEntry &right) { return left.startTimeMs < right.startTimeMs; });

    for (size_t entryIndex = 0; entryIndex < entries.size(); entryIndex++) {
        const RecordingEntry &entry = entries[entryIndex];
        RecordingSegment segment;
        segment.recordingId = entry.recordingId;
        segment.startTimeMs = entry.startTimeMs;
        segment.filePath = entry.filePath;
        if (entry.endTimeMs != kUnfinishedEndTimeMs) {
            segment.endTimeMs = entry.endTimeMs;
        } else if (entryIndex + 1 < entries.size()) {
            segment.endTimeMs = entries[entryIndex + 1].startTimeMs; // 没收尾的段（kill -9 后还没修）：到下一段开头为止
        } else {
            segment.endTimeMs = unfinishedEndTimeMs;                 // 最后一段还在录
        }
        if (segment.endTimeMs <= segment.startTimeMs) {
            LOGW(kTag, "跳过长度 ≤ 0 的段 %s", segment.filePath.c_str());
            continue;
        }
        // 计划第 6 节风险 5：录像期间系统时间被往回调过，会出现重叠的段 → 前一段截到后一段开头
        if (!segments.empty() && segments.back().endTimeMs > segment.startTimeMs) {
            LOGW(kTag, "段 %s 和前一段重叠 %lld ms，前一段截短", segment.filePath.c_str(),
                 static_cast<long long>(segments.back().endTimeMs - segment.startTimeMs));
            segments.back().endTimeMs = segment.startTimeMs;
            if (segments.back().endTimeMs <= segments.back().startTimeMs) {
                segments.pop_back();
            }
        }
        segments.push_back(std::move(segment));
    }
}

LocateResult RecordingTimeline::locate(int64_t targetTimeMs) const {
    LocateResult result;
    if (segments.empty()) {
        return result; // NoRecording
    }
    // upper_bound：第一个 startTimeMs > 目标的段。它前面那一段（如果有）是唯一可能包含目标的段
    const auto nextSegmentIt =
            std::upper_bound(segments.begin(), segments.end(), targetTimeMs,
                             [](int64_t timeMs, const RecordingSegment &segment) { return timeMs < segment.startTimeMs; });
    const int nextSegmentIndex = static_cast<int>(nextSegmentIt - segments.begin());

    if (nextSegmentIndex > 0) {
        const RecordingSegment &candidate = segments[nextSegmentIndex - 1];
        if (targetTimeMs < candidate.endTimeMs) { // 左闭右开：等于 endTimeMs 算下一段或空档
            result.kind = LocateResult::Kind::InSegment;
            result.segmentIndex = nextSegmentIndex - 1;
            result.offsetInFileUs = (targetTimeMs - candidate.startTimeMs) * 1000;
            return result;
        }
    }
    if (nextSegmentIndex >= static_cast<int>(segments.size())) {
        result.kind = LocateResult::Kind::AfterLastSegment;
        return result;
    }
    result.kind = LocateResult::Kind::InGap; // 两段之间的空档，或者第一段之前
    result.segmentIndex = nextSegmentIndex;
    return result;
}

std::vector<std::pair<int64_t, int64_t>> RecordingTimeline::listGaps() const {
    std::vector<std::pair<int64_t, int64_t>> gaps;
    for (size_t segmentIndex = 1; segmentIndex < segments.size(); segmentIndex++) {
        const int64_t gapStartMs = segments[segmentIndex - 1].endTimeMs;
        const int64_t gapEndMs = segments[segmentIndex].startTimeMs;
        if (gapEndMs - gapStartMs > kGapToleranceMs) {
            gaps.emplace_back(gapStartMs, gapEndMs);
        }
    }
    return gaps;
}
