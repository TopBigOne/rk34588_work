#include "playback/segment_reader.h"

#include <filesystem>
#include <utility>

#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "SegmentReader";

void SegmentReader::closeSegment() {
    convertedPackets.clear();
    annexbConverterPtr.reset();
    demuxerPtr.reset();
    currentSegmentIndex = -1;
}

bool SegmentReader::openSegment(int segmentIndex) {
    closeSegment();
    const RecordingSegment &segment = timeline.getSegments()[segmentIndex];
    auto newDemuxerPtr = std::make_unique<Mp4Demuxer>();
    if (!newDemuxerPtr->open(segment.filePath.c_str()) || newDemuxerPtr->getVideoStream() == nullptr) {
        LOGW(kTag, "段 %d 打不开：%s", segmentIndex, segment.filePath.c_str());
        if (skipCallback) {
            skipCallback(segmentIndex, "文件打不开：" + std::filesystem::path(segment.filePath).filename().string());
        }
        return false;
    }
    auto newConverterPtr = std::make_unique<AnnexbConverter>();
    if (!newConverterPtr->init(newDemuxerPtr->getVideoStream())) {
        return false;
    }
    demuxerPtr = std::move(newDemuxerPtr);
    annexbConverterPtr = std::move(newConverterPtr);
    currentSegmentIndex = segmentIndex;
    isNextPacketFirstInSegment = true;
    return true;
}

bool SegmentReader::openNextReadableSegment(int firstCandidateIndex) {
    const int segmentCount = static_cast<int>(timeline.getSegments().size());
    for (int segmentIndex = firstCandidateIndex; segmentIndex < segmentCount; segmentIndex++) {
        if (openSegment(segmentIndex)) {
            return true;
        }
        // 索引里有、文件没了或坏了（第 40 周故障注入 1）：跳过，当作空档
    }
    closeSegment();
    return false;
}

LocateResult SegmentReader::openAt(int64_t targetTimeMs) {
    const double startMs = getSteadyTimeUs() / 1000.0;
    lastSeekMs = 0;
    const LocateResult locateResult = timeline.locate(targetTimeMs);
    // 第 40 周加：目标还在当前打开的这一段，就在这个文件里 seek，不重新打开。
    // 板子上打开一个 60 秒的 fMP4 要 100～150 ms，seek 不到 1 ms（第 39 周实测），拖动预览时差别很明显
    if (locateResult.kind == LocateResult::Kind::InSegment && locateResult.segmentIndex == currentSegmentIndex &&
        demuxerPtr) {
        convertedPackets.clear();
        annexbConverterPtr->flush();
        const double seekStartMs = getSteadyTimeUs() / 1000.0;
        const bool isSeekOk = demuxerPtr->seekTo(locateResult.offsetInFileUs);
        lastSeekMs = getSteadyTimeUs() / 1000.0 - seekStartMs;
        if (isSeekOk) {
            isNextPacketFirstInSegment = false;
            lastOpenAndSeekMs = getSteadyTimeUs() / 1000.0 - startMs;
            return locateResult;
        }
        LOGW(kTag, "在已打开的段 %d 里 seek 失败，重新打开", currentSegmentIndex);
    }
    closeSegment();
    if (locateResult.kind == LocateResult::Kind::InSegment) {
        if (openSegment(locateResult.segmentIndex)) {
            // 偏移为 0 时不 seek：刚打开就在文件开头
            if (locateResult.offsetInFileUs > 0) {
                const double seekStartMs = getSteadyTimeUs() / 1000.0;
                const bool isSeekOk = demuxerPtr->seekTo(locateResult.offsetInFileUs);
                lastSeekMs = getSteadyTimeUs() / 1000.0 - seekStartMs;
                if (!isSeekOk) {
                    LOGW(kTag, "seek 失败，从段 %d 开头读", locateResult.segmentIndex);
                    openSegment(locateResult.segmentIndex);
                }
            }
        } else {
            openNextReadableSegment(locateResult.segmentIndex + 1);
        }
    } else if (locateResult.kind == LocateResult::Kind::InGap) {
        openNextReadableSegment(locateResult.segmentIndex);
    }
    lastOpenAndSeekMs = getSteadyTimeUs() / 1000.0 - startMs;
    return locateResult;
}

SegmentReadResult SegmentReader::readVideoPacket(VideoPacket &outputPacket) {
    while (true) {
        if (currentSegmentIndex < 0) {
            return SegmentReadResult::EndOfRecording;
        }
        if (!convertedPackets.empty()) {
            const AVStream *videoStream = demuxerPtr->getVideoStream();
            const RecordingSegment &segment = timeline.getSegments()[currentSegmentIndex];
            outputPacket.packetPtr = std::move(convertedPackets.front());
            convertedPackets.pop_front();
            const int64_t ptsUs = convertToMicroseconds(outputPacket.packetPtr->pts, videoStream->time_base);
            // N3 约定文件内 PTS 从 0 开始，所以 PTS 就是“离段首多远”
            outputPacket.frameTimeUs = segment.startTimeMs * 1000 + (ptsUs == kNoPtsUs ? 0 : ptsUs);
            outputPacket.isKeyFrame = (outputPacket.packetPtr->flags & AV_PKT_FLAG_KEY) != 0;
            outputPacket.segmentIndex = currentSegmentIndex;
            outputPacket.isFirstInSegment = isNextPacketFirstInSegment;
            isNextPacketFirstInSegment = false;
            return SegmentReadResult::Packet;
        }

        AvPacketPtr rawPacketPtr;
        const ReadPacketResult readResult = demuxerPtr->readPacket(rawPacketPtr);
        if (readResult != ReadPacketResult::Packet) {
            // 读完了，或者文件尾坏了（kill -9 截断、第 40 周故障注入 2）：都接着读下一段
            if (readResult == ReadPacketResult::Error) {
                LOGW(kTag, "段 %d 读到一半出错，跳到下一段", currentSegmentIndex);
                if (skipCallback) {
                    skipCallback(currentSegmentIndex,
                                 "文件读到一半出错："
                                         + std::filesystem::path(timeline.getSegments()[currentSegmentIndex].filePath)
                                                   .filename()
                                                   .string());
                }
            }
            if (!openNextReadableSegment(currentSegmentIndex + 1)) {
                return SegmentReadResult::EndOfRecording;
            }
            continue;
        }
        if (rawPacketPtr->stream_index != demuxerPtr->getVideoStream()->index) {
            continue;
        }
        if (rawPacketPtr->flags & AV_PKT_FLAG_CORRUPT) {
            continue; // kill -9 留下的被截断的最后一帧（N3 第 14 周 probeMp4DurationMs 也这样跳过）
        }
        readBytes += rawPacketPtr->size;
        std::vector<AvPacketPtr> annexbPackets;
        if (!annexbConverterPtr->convert(std::move(rawPacketPtr), annexbPackets)) {
            return SegmentReadResult::Error;
        }
        for (AvPacketPtr &annexbPacketPtr : annexbPackets) {
            convertedPackets.push_back(std::move(annexbPacketPtr));
        }
    }
}
