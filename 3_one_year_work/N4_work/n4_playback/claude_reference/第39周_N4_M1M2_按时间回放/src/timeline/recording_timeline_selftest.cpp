#include "timeline/recording_timeline_selftest.h"

#include <cstdio>
#include <string>

#include "timeline/recording_timeline.h"

static int g_selftestFailedCount = 0;

#define SELFTEST_CHECK(condition)                                                                                      \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            std::printf("  通过：%s\n", #condition);                                                                 \
        } else {                                                                                                       \
            std::printf("  失败：%s（%s:%d）\n", #condition, __FILE__, __LINE__);                                    \
            g_selftestFailedCount++;                                                                                   \
        }                                                                                                              \
    } while (0)

static RecordingEntry makeEntry(int64_t recordingId, int64_t startTimeMs, int64_t endTimeMs) {
    RecordingEntry entry;
    entry.recordingId = recordingId;
    entry.startTimeMs = startTimeMs;
    entry.endTimeMs = endTimeMs;
    entry.filePath = "fake_" + std::to_string(recordingId) + ".mp4";
    return entry;
}

int runRecordingTimelineSelftest() {
    g_selftestFailedCount = 0;
    using Kind = LocateResult::Kind;

    std::printf("[时间轴：空]\n");
    RecordingTimeline emptyTimeline;
    emptyTimeline.loadFromEntries({}, 0);
    SELFTEST_CHECK(emptyTimeline.locate(1000).kind == Kind::NoRecording);

    // 段 A [10000, 70000)、段 B [70000, 130000) 连续；段 C [200000, 260000) 前面空 70 秒。故意打乱顺序
    std::printf("[时间轴：3 段 1 个空档]\n");
    RecordingTimeline timeline;
    timeline.loadFromEntries({makeEntry(3, 200000, 260000), makeEntry(1, 10000, 70000), makeEntry(2, 70000, 130000)},
                             0);
    SELFTEST_CHECK(timeline.getSegments().size() == 3);
    SELFTEST_CHECK(timeline.getSegments()[0].recordingId == 1);

    const LocateResult atStart = timeline.locate(10000); // 刚好等于第一段开头
    SELFTEST_CHECK(atStart.kind == Kind::InSegment && atStart.segmentIndex == 0 && atStart.offsetInFileUs == 0);

    const LocateResult inMiddle = timeline.locate(40500);
    SELFTEST_CHECK(inMiddle.kind == Kind::InSegment && inMiddle.segmentIndex == 0 &&
                   inMiddle.offsetInFileUs == 30500000);

    const LocateResult atEndOfA = timeline.locate(70000); // 等于 A 的结尾（左闭右开）→ B 的开头
    SELFTEST_CHECK(atEndOfA.kind == Kind::InSegment && atEndOfA.segmentIndex == 1 && atEndOfA.offsetInFileUs == 0);

    const LocateResult atEndOfB = timeline.locate(130000); // 等于 B 的结尾 → 空档，后面是 C
    SELFTEST_CHECK(atEndOfB.kind == Kind::InGap && atEndOfB.segmentIndex == 2);

    const LocateResult inGap = timeline.locate(150000);
    SELFTEST_CHECK(inGap.kind == Kind::InGap && inGap.segmentIndex == 2);

    const LocateResult beforeFirst = timeline.locate(5000); // 第一段之前 → 也算空档，后面是 A
    SELFTEST_CHECK(beforeFirst.kind == Kind::InGap && beforeFirst.segmentIndex == 0);

    const LocateResult lastMillisecond = timeline.locate(259999);
    SELFTEST_CHECK(lastMillisecond.kind == Kind::InSegment && lastMillisecond.segmentIndex == 2);

    SELFTEST_CHECK(timeline.locate(260000).kind == Kind::AfterLastSegment);
    SELFTEST_CHECK(timeline.locate(999999).kind == Kind::AfterLastSegment);

    const auto gaps = timeline.listGaps();
    SELFTEST_CHECK(gaps.size() == 1 && gaps[0].first == 130000 && gaps[0].second == 200000);

    std::printf("[时间轴：首尾差 20 ms 不算空档]\n");
    RecordingTimeline nearlyContinuousTimeline;
    nearlyContinuousTimeline.loadFromEntries({makeEntry(1, 0, 60000), makeEntry(2, 60020, 120000)}, 0);
    SELFTEST_CHECK(nearlyContinuousTimeline.listGaps().empty());
    SELFTEST_CHECK(nearlyContinuousTimeline.locate(60010).kind == Kind::InGap); // 那 20 ms 里没有画面

    std::printf("[时间轴：没收尾的段]\n");
    RecordingTimeline unfinishedTimeline;
    unfinishedTimeline.loadFromEntries(
            {makeEntry(1, 0, kUnfinishedEndTimeMs), makeEntry(2, 60000, kUnfinishedEndTimeMs)}, 90000);
    SELFTEST_CHECK(unfinishedTimeline.getSegments().size() == 2);
    SELFTEST_CHECK(unfinishedTimeline.getSegments()[0].endTimeMs == 60000); // 到下一段开头
    SELFTEST_CHECK(unfinishedTimeline.getSegments()[1].endTimeMs == 90000); // 最后一段到给定的结束时间

    std::printf("[时间轴：重叠的段（系统时间往回调过）]\n");
    RecordingTimeline overlappedTimeline;
    overlappedTimeline.loadFromEntries({makeEntry(1, 0, 60000), makeEntry(2, 50000, 110000)}, 0);
    SELFTEST_CHECK(overlappedTimeline.getSegments().size() == 2);
    SELFTEST_CHECK(overlappedTimeline.getSegments()[0].endTimeMs == 50000);
    SELFTEST_CHECK(overlappedTimeline.locate(55000).segmentIndex == 1);

    std::printf("时间轴自测：%s（失败 %d 条）\n", g_selftestFailedCount == 0 ? "全部通过" : "有失败",
                g_selftestFailedCount);
    return g_selftestFailedCount;
}
