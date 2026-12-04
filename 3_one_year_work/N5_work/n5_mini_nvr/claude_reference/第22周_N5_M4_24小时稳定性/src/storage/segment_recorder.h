// 来源：3_one_year_work/N3_work/n3_recorder/claude_reference/第14周_N3_M4_循环覆盖和断电保护/src/storage/segment_recorder.h
#pragma once

#include <cstdint>
#include <string>

#include "common/encoded_frame.h"
#include "storage/record_index.h"
#include "storage/storage_reclaimer.h"
#include "storage/mp4_file_writer.h"

struct SegmentRecorderConfig {
    std::string recordRootPath;      // 例 /userdata/n3_rec
    int channelIndex = 0;            // 0～3
    int segmentDurationSeconds = 60; // 测试 60，产品 600
    bool shouldFragment = false;     // M4 起为 true
};

// 一路录像：按时长在 IDR 处切成一个个 MP4。每个文件第一帧 PTS = 0（给 N4 的约定，计划第 7 节）
class SegmentRecorder {
public:
    // recordIndex 可以是 nullptr（M2 的用法）；不为空时：开段插一条（结束时间 NULL），关段补结束时间和大小。不拥有它
    // storageReclaimer 可以是 nullptr；不为空时，开每个新段之前先按配额删最早的段（M4 起）。都不拥有
    bool open(const SegmentRecorderConfig &requestedConfig, const VideoTrackParams &trackParams,
              RecordIndex *requestedRecordIndex = nullptr, StorageReclaimer *requestedStorageReclaimer = nullptr);
    // 到时间且是 IDR → 切段；第一帧不是 IDR 就丢，直到 IDR。返回 false = 写盘出错
    bool writeFrame(const EncodedFrame &frame);
    void markDiscontinuity(); // 上游重连 / 时间戳倒退：下一个 IDR 强制开新段
    void updateTrackParams(const VideoTrackParams &trackParams); // 下一段起用新的 SPS/PPS
    bool close();

    int getClosedSegmentCount() const { return closedSegmentCount; }
    int getWrittenFrameCount() const { return writtenFrameCount; }
    int getSkippedBeforeKeyFrameCount() const { return skippedBeforeKeyFrameCount; }
    int getReclaimedSegmentCount() const { return reclaimedSegmentCount; }
    int getReorderedDroppedCount() const { return reorderedDroppedCount; }

private:
    bool startNewSegment(const EncodedFrame &keyFrame);
    bool closeCurrentSegment();

    SegmentRecorderConfig config;
    RecordIndex *recordIndex = nullptr;
    StorageReclaimer *storageReclaimer = nullptr;
    int64_t lastClosedSegmentBytes = 0; // 估计下一段有多大（给回收用）
    int reclaimedSegmentCount = 0;
    int64_t currentRecordingId = -1;
    int64_t lastWrittenPtsIn90kHz = -1;  // 当前段最后一帧的 PTS（段内从 0 起）
    int64_t lastFrameDurationIn90kHz = 0; // 最后两帧的间隔，当作最后一帧的时长
    VideoTrackParams currentTrackParams;
    Mp4FileWriter mp4Writer;
    bool isOpened = false;
    bool isDiscontinuityPending = false;
    int64_t segmentStartTimestamp = 0;     // 段首帧的 extendedRtpTimestamp
    int64_t segmentStartWallClockMs = 0;   // 段首帧对应的墙上时间
    int64_t lastFrameTimestamp = -1;
    // 墙上时间的锚点：第一帧（或断流后第一帧）时取一次系统时间，之后的段首时间 = 锚点 + 码流时间差。
    // 这样输入比实时快（读文件）时文件名也不会撞，而且文件名时间和 PTS 对得上
    int64_t anchorTimestamp = -1;
    int64_t anchorWallClockMs = 0;
    int closedSegmentCount = 0;
    int reorderedDroppedCount = 0; // 时间戳小幅倒退（B 帧 / 乱序）丢掉的帧
    int writtenFrameCount = 0;
    int skippedBeforeKeyFrameCount = 0;
};
