#pragma once

#include <cstdint>
#include <memory>

#include "common/mpp_utils.h"
#include "playback/segment_reader.h"
#include "video/mpp_video_decoder.h"

enum class DecodeResult { Frame, EndOfRecording, Error };

struct DecodeStats {
    int decodedFrameCount = 0;   // 解出来、带画面的帧
    int errorFrameCount = 0;     // 带错误标志或被丢弃的帧
    int skippedPacketCount = 0;  // 读出来没送解码器的包（第 40 周 I 帧模式）
    int64_t totalDecodeUs = 0;   // 从“开始等这一帧”到“取到这一帧”，包括读包、送包
    int64_t maxDecodeUs = 0;
};

// SegmentReader + MppVideoDecoder：按时间 seek，一帧一帧取解码后的画面，帧上带墙上时间。
// M1 直接用它；PlaybackEngine 在它外面加播放时钟
class DecodedFrameSource {
public:
    explicit DecodedFrameSource(const RecordingTimeline &requestedTimeline) : segmentReader(requestedTimeline) {}

    // 清空解码器，重新定位。第一次调用时按第一个能打开的段的格式创建解码器
    LocateResult seekTo(int64_t targetTimeMs);
    // 取下一帧（显示顺序）。frameTimeUs = 送包时带进去的墙上时间，MPP 原样带到帧上
    DecodeResult decodeNextFrame(MppFramePtr &outputFramePtr, int64_t &frameTimeUs);

    // 第 40 周加：只把关键帧送进解码器（8× 以上），其他包读出来就扔。切换后要 seekTo 一次
    void setShouldDecodeKeyFramesOnly(bool requestedShouldDecodeKeyFramesOnly) {
        shouldDecodeKeyFramesOnly = requestedShouldDecodeKeyFramesOnly;
    }
    bool isDecodingKeyFramesOnly() const { return shouldDecodeKeyFramesOnly; }
    void setShouldUseImmediateOutput(bool requestedShouldUseImmediateOutput); // 解码器建好前后都能设

    SegmentReader &getSegmentReader() { return segmentReader; }
    const SegmentReader &getSegmentReader() const { return segmentReader; }
    const DecodeStats &getStats() const { return stats; }
    int64_t getFirstPacketTimeUsAfterSeek() const { return firstPacketTimeUsAfterSeek; } // seek 后第一个包（IDR）的时间

private:
    bool ensureDecoderCreated();

    SegmentReader segmentReader;
    std::unique_ptr<MppVideoDecoder> decoderPtr;
    VideoPacket pendingPacket;           // 读出来、还没送进去的包（解码器输入队列满时先留着）
    bool hasPendingPacket = false;
    bool hasSentEndOfStream = false;
    bool hasReceivedEndOfStream = false;
    int64_t endOfStreamSentUs = 0;      // 发 EOS 时的单调时钟，跨多次 decodeNextFrame 用
    int64_t firstPacketTimeUsAfterSeek = -1;
    DecodeStats stats;
    bool shouldDecodeKeyFramesOnly = false;
    bool shouldUseImmediateOutput = false;
};
