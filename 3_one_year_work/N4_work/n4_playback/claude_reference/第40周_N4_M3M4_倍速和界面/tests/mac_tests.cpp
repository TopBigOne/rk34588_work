// Mac 上跑：./build-mac/n4_mac_tests <测试录像根目录>
// 测试录像用 ./prepare_test_recordings_on_mac.sh 生成（N3 程序录 4 段 fMP4，再删掉第 3 段造一个空档）
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "common/time_text.h"
#include "common/time_utils.h"
#include "demux/mp4_demuxer.h"
#include "index/record_index.h"
#include "playback/playback_clock.h"
#include "playback/segment_reader.h"
#include "timeline/recording_timeline.h"
#include "timeline/recording_timeline_selftest.h"

static int g_failedCount = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            std::printf("  通过：%s\n", #condition);                                                                 \
        } else {                                                                                                       \
            std::printf("  失败：%s（%s:%d）\n", #condition, __FILE__, __LINE__);                                    \
            g_failedCount++;                                                                                           \
        }                                                                                                              \
    } while (0)

static void testPlaybackClock() {
    std::printf("[播放时钟]\n");
    int64_t fakeSteadyUs = 1'000'000;
    PlaybackClock playbackClock([&fakeSteadyUs] { return fakeSteadyUs; });
    playbackClock.start(5000);
    CHECK(playbackClock.getPositionMs() == 5000);
    fakeSteadyUs += 1'000'000;
    CHECK(playbackClock.getPositionMs() == 6000);
    playbackClock.setRate(4.0); // 改倍速位置不跳
    CHECK(playbackClock.getPositionMs() == 6000);
    fakeSteadyUs += 500'000;
    CHECK(playbackClock.getPositionMs() == 8000);
    CHECK(playbackClock.computeWaitUs(9'000'000) == 250'000); // 还差 1 秒墙上时间，4× 只要 0.25 秒
    playbackClock.setPaused(true);
    fakeSteadyUs += 10'000'000;
    CHECK(playbackClock.getPositionMs() == 8000);
    playbackClock.setPaused(false);
    fakeSteadyUs += 250'000;
    CHECK(playbackClock.getPositionMs() == 9000);
    playbackClock.jumpTo(100000);
    CHECK(playbackClock.getPositionMs() == 100000);
    playbackClock.setRate(1.0);
    fakeSteadyUs += 33'000;
    CHECK(playbackClock.getPositionUs() == 100'033'000);
}

// 用一个新的 demuxer 数一个文件里有几个视频包
static int countVideoPackets(const std::string &filePath) {
    Mp4Demuxer demuxer;
    if (!demuxer.open(filePath.c_str())) {
        return -1;
    }
    int packetCount = 0;
    AvPacketPtr packetPtr;
    while (demuxer.readPacket(packetPtr) == ReadPacketResult::Packet) {
        if (packetPtr->stream_index == demuxer.getVideoStream()->index) {
            packetCount++;
        }
    }
    return packetCount;
}

// 从头到尾读完：帧时间连续性、切段间隔、总帧数
static void testReadAcrossSegments(const RecordingTimeline &timeline) {
    std::printf("[跨段读包]\n");
    SegmentReader segmentReader(timeline);
    const LocateResult locateResult = segmentReader.openAt(timeline.getSegments()[0].startTimeMs);
    CHECK(locateResult.kind == LocateResult::Kind::InSegment && locateResult.offsetInFileUs == 0);

    VideoPacket videoPacket;
    int packetCount = 0;
    int64_t lastFrameTimeUs = -1;
    int64_t maxIntervalInSegmentUs = 0;
    std::vector<int64_t> switchIntervalsUs; // 切段时：上一段末帧 → 下一段首帧
    bool isEveryFirstPacketKey = true;
    while (segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet) {
        if (lastFrameTimeUs >= 0) {
            const int64_t intervalUs = videoPacket.frameTimeUs - lastFrameTimeUs;
            if (videoPacket.isFirstInSegment) {
                switchIntervalsUs.push_back(intervalUs);
            } else {
                maxIntervalInSegmentUs = std::max(maxIntervalInSegmentUs, intervalUs);
            }
        }
        if (videoPacket.isFirstInSegment && !videoPacket.isKeyFrame) {
            isEveryFirstPacketKey = false;
        }
        lastFrameTimeUs = videoPacket.frameTimeUs;
        packetCount++;
    }
    int expectedPacketCount = 0;
    for (const RecordingSegment &segment : timeline.getSegments()) {
        expectedPacketCount += countVideoPackets(segment.filePath);
    }
    std::printf("  读出 %d 包，各文件之和 %d；段内最大帧间隔 %.1f ms\n", packetCount, expectedPacketCount,
                maxIntervalInSegmentUs / 1000.0);
    for (size_t switchIndex = 0; switchIndex < switchIntervalsUs.size(); switchIndex++) {
        std::printf("  切段 %zu → %zu：间隔 %.1f ms\n", switchIndex, switchIndex + 1,
                    switchIntervalsUs[switchIndex] / 1000.0);
    }
    CHECK(packetCount == expectedPacketCount);
    CHECK(isEveryFirstPacketKey);
    CHECK(maxIntervalInSegmentUs <= 34'000);
    CHECK(switchIntervalsUs.size() == timeline.getSegments().size() - 1);
    const auto gaps = timeline.listGaps();
    for (size_t switchIndex = 0; switchIndex < switchIntervalsUs.size(); switchIndex++) {
        const RecordingSegment &previousSegment = timeline.getSegments()[switchIndex];
        const RecordingSegment &nextSegment = timeline.getSegments()[switchIndex + 1];
        const int64_t indexGapMs = nextSegment.startTimeMs - previousSegment.endTimeMs;
        // 连续的段：间隔 ≈ 1 帧（33.3 ms ± 1 ms）；有空档：≈ 空档长度 + 1 帧
        const int64_t expectedIntervalUs = indexGapMs * 1000 + 33'333;
        CHECK(std::llabs(switchIntervalsUs[switchIndex] - expectedIntervalUs) <= 1'500);
    }
}

static void testOpenAtPositions(const RecordingTimeline &timeline) {
    std::printf("[按时间打开]\n");
    const auto &segments = timeline.getSegments();
    SegmentReader segmentReader(timeline);
    VideoPacket videoPacket;

    // 段中间：第一个包是 IDR，不晚于目标，离目标 ≤ 2 秒（aaa.264 最长 IDR 间隔）
    for (const int64_t offsetMs : {0LL, 1LL, 30500LL, 59000LL}) {
        const int64_t targetTimeMs = segments[1].startTimeMs + offsetMs;
        const LocateResult locateResult = segmentReader.openAt(targetTimeMs);
        CHECK(locateResult.kind == LocateResult::Kind::InSegment && locateResult.segmentIndex == 1);
        CHECK(segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet);
        const int64_t distanceMs = targetTimeMs - videoPacket.frameTimeUs / 1000;
        std::printf("  偏移 %lld ms → 第一个包 %s，离目标 %lld ms，打开 + seek %.2f ms（seek %.2f ms）\n",
                    static_cast<long long>(offsetMs), videoPacket.isKeyFrame ? "IDR" : "非 IDR",
                    static_cast<long long>(distanceMs), segmentReader.getLastOpenAndSeekMs(),
                    segmentReader.getLastSeekMs());
        CHECK(videoPacket.isKeyFrame);
        CHECK(distanceMs >= 0 && distanceMs <= 2000);
    }

    const auto gaps = timeline.listGaps();
    CHECK(gaps.size() == 1);
    if (gaps.size() == 1) {
        const int64_t inGapTimeMs = (gaps[0].first + gaps[0].second) / 2;
        const LocateResult locateResult = segmentReader.openAt(inGapTimeMs);
        CHECK(locateResult.kind == LocateResult::Kind::InGap);
        CHECK(segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet);
        CHECK(videoPacket.frameTimeUs / 1000 == gaps[0].second); // 后面那一段的第一帧
        CHECK(videoPacket.isFirstInSegment && videoPacket.isKeyFrame);
    }
    const LocateResult afterLastResult = segmentReader.openAt(segments.back().endTimeMs + 1000);
    CHECK(afterLastResult.kind == LocateResult::Kind::AfterLastSegment);
    CHECK(segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::EndOfRecording);
}

// 找顶层 mfra box 的位置；没有返回 -1
static int64_t findTopLevelMfraOffset(const std::string &filePath) {
    std::ifstream inputFile(filePath, std::ios::binary);
    int64_t offset = 0;
    const int64_t fileSize = static_cast<int64_t>(std::filesystem::file_size(filePath));
    while (offset + 8 <= fileSize) {
        unsigned char header[16];
        inputFile.seekg(offset);
        inputFile.read(reinterpret_cast<char *>(header), 8);
        uint64_t boxSize = (uint64_t(header[0]) << 24) | (uint64_t(header[1]) << 16) | (uint64_t(header[2]) << 8) |
                           uint64_t(header[3]);
        const std::string boxType(reinterpret_cast<char *>(header + 4), 4);
        if (boxSize == 1) { // 64 位长度
            inputFile.read(reinterpret_cast<char *>(header + 8), 8);
            boxSize = 0;
            for (int byteIndex = 8; byteIndex < 16; byteIndex++) {
                boxSize = (boxSize << 8) | header[byteIndex];
            }
        }
        if (boxType == "mfra") {
            return offset;
        }
        if (boxSize < 8) {
            return -1;
        }
        offset += static_cast<int64_t>(boxSize);
    }
    return -1;
}

// 正常关闭的 fMP4（末尾有 mfra）vs 去掉 mfra 的副本（模拟 kill -9）：同一个时间点打开 + seek 各 3 次
static void testSeekTimeWithAndWithoutMfra(const RecordingTimeline &timeline, const std::string &scratchDir) {
    std::printf("[seek 耗时：有 mfra vs 没有 mfra]\n");
    const RecordingSegment &segment = timeline.getSegments()[0];
    const int64_t mfraOffset = findTopLevelMfraOffset(segment.filePath);
    CHECK(mfraOffset > 0);
    if (mfraOffset <= 0) {
        return;
    }
    const std::string truncatedPath = scratchDir + "/no_mfra.mp4";
    std::filesystem::copy_file(segment.filePath, truncatedPath, std::filesystem::copy_options::overwrite_existing);
    std::filesystem::resize_file(truncatedPath, static_cast<uintmax_t>(mfraOffset));
    CHECK(findTopLevelMfraOffset(truncatedPath) < 0);

    RecordingEntry normalEntry;
    normalEntry.recordingId = 1;
    normalEntry.startTimeMs = segment.startTimeMs;
    normalEntry.endTimeMs = segment.endTimeMs;
    normalEntry.filePath = segment.filePath;
    RecordingEntry truncatedEntry = normalEntry;
    truncatedEntry.filePath = truncatedPath;

    for (const RecordingEntry &entry : {normalEntry, truncatedEntry}) {
        RecordingTimeline singleSegmentTimeline;
        singleSegmentTimeline.loadFromEntries({entry}, 0);
        SegmentReader segmentReader(singleSegmentTimeline);
        const int64_t targetTimeMs = segment.startTimeMs + 50'000;
        std::string timingText;
        bool isEveryResultOk = true;
        for (int runIndex = 0; runIndex < 3; runIndex++) {
            segmentReader.openAt(targetTimeMs);
            VideoPacket videoPacket;
            const bool hasPacket = segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet;
            const int64_t distanceMs = targetTimeMs - videoPacket.frameTimeUs / 1000;
            isEveryResultOk = isEveryResultOk && hasPacket && videoPacket.isKeyFrame && distanceMs >= 0 &&
                              distanceMs <= 2000;
            char runText[64];
            std::snprintf(runText, sizeof(runText), "  %.2f ms（seek %.2f ms）", segmentReader.getLastOpenAndSeekMs(),
                          segmentReader.getLastSeekMs());
            timingText += runText;
        }
        std::printf("  %s 打开 + seek：%s\n", entry.filePath == truncatedPath ? "没有 mfra" : "有 mfra  ",
                    timingText.c_str());
        CHECK(isEveryResultOk);
    }
}

// 第 40 周：目标还在当前段里，就不重新打开文件
static void testSeekWithinOpenSegment(const RecordingTimeline &timeline) {
    std::printf("[同一段内 seek 不重新打开]\n");
    const RecordingSegment &segment = timeline.getSegments()[1];
    SegmentReader segmentReader(timeline);
    segmentReader.openAt(segment.startTimeMs + 10'000);
    const double firstOpenMs = segmentReader.getLastOpenAndSeekMs();
    VideoPacket videoPacket;
    segmentReader.readVideoPacket(videoPacket);
    const int64_t targetTimeMs = segment.startTimeMs + 40'000;
    const LocateResult locateResult = segmentReader.openAt(targetTimeMs);
    const double secondOpenMs = segmentReader.getLastOpenAndSeekMs();
    std::printf("  第一次打开 + seek %.2f ms，同一段里再 seek %.2f ms\n", firstOpenMs, secondOpenMs);
    CHECK(locateResult.kind == LocateResult::Kind::InSegment && locateResult.segmentIndex == 1);
    CHECK(secondOpenMs < firstOpenMs / 5);
    CHECK(segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet);
    const int64_t distanceMs = targetTimeMs - videoPacket.frameTimeUs / 1000;
    CHECK(videoPacket.isKeyFrame && distanceMs >= 0 && distanceMs <= 2000);
    CHECK(!videoPacket.isFirstInSegment);
}

// 索引里有、文件没了：跳过这一段读下一段
static void testMissingFileIsSkipped(const RecordingTimeline &timeline) {
    std::printf("[文件被删：跳过]\n");
    const auto &segments = timeline.getSegments();
    std::vector<RecordingEntry> entries;
    for (size_t segmentIndex = 0; segmentIndex < 2; segmentIndex++) {
        RecordingEntry entry;
        entry.recordingId = static_cast<int64_t>(segmentIndex + 1);
        entry.startTimeMs = segments[segmentIndex].startTimeMs;
        entry.endTimeMs = segments[segmentIndex].endTimeMs;
        entry.filePath = segmentIndex == 0 ? "/不存在的目录/deleted.mp4" : segments[segmentIndex].filePath;
        entries.push_back(entry);
    }
    RecordingTimeline brokenTimeline;
    brokenTimeline.loadFromEntries(entries, 0);
    SegmentReader segmentReader(brokenTimeline);
    segmentReader.openAt(segments[0].startTimeMs + 10'000);
    VideoPacket videoPacket;
    CHECK(segmentReader.readVideoPacket(videoPacket) == SegmentReadResult::Packet);
    CHECK(videoPacket.segmentIndex == 1 && videoPacket.frameTimeUs / 1000 == segments[1].startTimeMs);
}

static void testTimeText() {
    std::printf("[时间文字]\n");
    CHECK(parseLocalTimeTextToMs("1795937503868") == 1795937503868LL);
    const int64_t parsedMs = parseLocalTimeTextToMs("2026-11-29 15:31:43.868");
    CHECK(parsedMs > 0 && formatMsAsLocalTimeText(parsedMs) == "2026-11-29 15:31:43.868");
    CHECK(parseLocalTimeTextToMs("2026-11-29 15:31:43") == parsedMs - 868);
    CHECK(parseLocalTimeTextToMs("2026-11-29") == -1);
    CHECK(parseLocalTimeTextToMs("abc") == -1);
    CHECK(parseLocalTimeTextToMs("2026-11-29 15:31:43x") == -1);
}

int main(int argc, char **argv) {
    testPlaybackClock();
    testTimeText();
    std::printf("[时间轴自测]\n");
    g_failedCount += runRecordingTimelineSelftest();

    if (argc < 2) {
        std::printf("没给测试录像目录，跳过读文件的测试。先跑 ./prepare_test_recordings_on_mac.sh\n");
    } else {
        const std::string recordRootPath = argv[1];
        RecordIndex recordIndex;
        RecordingTimeline timeline;
        CHECK(recordIndex.open(recordRootPath + "/record_index.db"));
        CHECK(timeline.load(recordIndex, 0, 0, INT64_MAX));
        std::printf("[测试录像] %zu 段，%zu 个空档\n", timeline.getSegments().size(), timeline.listGaps().size());
        CHECK(timeline.getSegments().size() == 3);
        if (timeline.getSegments().size() == 3) {
            testReadAcrossSegments(timeline);
            testOpenAtPositions(timeline);
            testSeekTimeWithAndWithoutMfra(timeline, recordRootPath);
            testMissingFileIsSkipped(timeline);
            testSeekWithinOpenSegment(timeline);
        }
    }
    std::printf("\n%s：失败 %d 条\n", g_failedCount == 0 ? "全部通过" : "有失败", g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
