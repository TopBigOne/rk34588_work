#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <deque>
#include <vector>
#include <memory>

#include "common/ffmpeg_utils.h"
#include "demux/mp4_demuxer.h"
#include "timeline/recording_timeline.h"
#include "video/annexb_converter.h"

struct VideoPacket {
    AvPacketPtr packetPtr;       // Annex-B，可以直接送 MPP
    int64_t frameTimeUs = 0;     // 墙上时间（Unix 微秒）= 段的 startTimeMs + 文件内 PTS
    bool isKeyFrame = false;     // AV_PKT_FLAG_KEY（N3 只给 IDR 打了这个标志）
    int segmentIndex = -1;
    bool isFirstInSegment = false;
};

enum class SegmentReadResult { Packet, EndOfRecording, Error };

// 跨文件读视频包：读完一个段（或者这个段打不开、读坏了）就打开下一段。
// timeline 要比 reader 活得久
class SegmentReader {
public:
    explicit SegmentReader(const RecordingTimeline &requestedTimeline) : timeline(requestedTimeline) {}

    // 第 40 周加：某一段打不开或读到一半坏了、被跳过时调用（界面上要给提示，故障注入 1、2）
    using SkipCallback = std::function<void(int segmentIndex, const std::string &reason)>;
    void setSkipCallback(SkipCallback requestedSkipCallback) { skipCallback = std::move(requestedSkipCallback); }

    // 定位并打开：InSegment → 打开那一段并 seek 到偏移之前最近的 IDR；InGap → 打开后面那一段，从头读。
    // 返回定位结果；AfterLastSegment / NoRecording 时什么都不打开
    LocateResult openAt(int64_t targetTimeMs);
    SegmentReadResult readVideoPacket(VideoPacket &outputPacket);

    int getCurrentSegmentIndex() const { return currentSegmentIndex; }
    // 当前段的编码格式；没打开段时 AV_CODEC_ID_NONE
    AVCodecID getCurrentCodecId() const {
        return demuxerPtr ? demuxerPtr->getVideoStream()->codecpar->codec_id : AV_CODEC_ID_NONE;
    }
    int64_t getReadBytes() const { return readBytes; }
    double getLastOpenAndSeekMs() const { return lastOpenAndSeekMs; } // 最近一次 openAt 打开 + seek 用了多久
    double getLastSeekMs() const { return lastSeekMs; }               // 其中 av_seek_frame 用了多久（没 seek 为 0）

private:
    bool openSegment(int segmentIndex); // 打开一段（不 seek）；失败返回 false
    bool openNextReadableSegment(int firstCandidateIndex); // 从这一段开始往后找第一个能打开的
    void closeSegment();

    const RecordingTimeline &timeline;
    SkipCallback skipCallback;
    std::unique_ptr<Mp4Demuxer> demuxerPtr; // Mp4Demuxer 只能 open 一次，每段新建一个
    std::unique_ptr<AnnexbConverter> annexbConverterPtr;
    std::deque<AvPacketPtr> convertedPackets; // 转换器一次可能吐出多个包
    int currentSegmentIndex = -1;
    bool isNextPacketFirstInSegment = false;
    int64_t readBytes = 0;
    double lastOpenAndSeekMs = 0;
    double lastSeekMs = 0;
};
