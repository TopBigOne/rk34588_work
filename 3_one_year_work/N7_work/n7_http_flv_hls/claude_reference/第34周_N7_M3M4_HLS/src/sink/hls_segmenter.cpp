#include "sink/hls_segmenter.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>

#include "common/log.h"

static const char *const kTag = "HlsSegmenter";

namespace {

constexpr const char *kPlaylistFileName = "live.m3u8";
// 移出列表的分片再多留 2 个才删：播放器可能刚拿到旧列表，正要下载它（推断：Apple 建议移出后保留一段时间）
constexpr int kExtraKeptSegmentCount = 2;

// 2026-11-29T09:05:17.123Z（UTC，ISO 8601）
std::string formatProgramDateTime(int64_t unixTimeMs) {
    const time_t seconds = static_cast<time_t>(unixTimeMs / 1000);
    tm utcTime{};
    gmtime_r(&seconds, &utcTime);
    char text[64];
    snprintf(text, sizeof(text), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", utcTime.tm_year + 1900, utcTime.tm_mon + 1,
             utcTime.tm_mday, utcTime.tm_hour, utcTime.tm_min, utcTime.tm_sec, static_cast<int>(unixTimeMs % 1000));
    return text;
}

// 删掉上次运行留下的 seg*.ts 和列表，免得播放器拿到旧的
void removeOldOutput(const std::string &directory) {
    DIR *directoryHandle = opendir(directory.c_str());
    if (directoryHandle == nullptr) {
        return;
    }
    while (dirent *entry = readdir(directoryHandle)) {
        const std::string name = entry->d_name;
        const bool isSegment = name.rfind("seg", 0) == 0 && name.size() > 3 && name.compare(name.size() - 3, 3, ".ts") == 0;
        if (isSegment || name.rfind(kPlaylistFileName, 0) == 0) {
            std::remove((directory + "/" + name).c_str());
        }
    }
    closedir(directoryHandle);
}

} // namespace

bool HlsSegmenter::open(const std::string &requestedOutputDirectory, const ParameterSets &parameterSets,
                        int requestedTargetDurationMs, int requestedWindowSegmentCount) {
    outputDirectory = requestedOutputDirectory;
    targetDurationUs = static_cast<int64_t>(requestedTargetDurationMs) * 1000;
    windowSegmentCount = requestedWindowSegmentCount;
    if (mkdir(outputDirectory.c_str(), 0755) != 0 && errno != EEXIST) {
        LOGE(kTag, "建不了目录 %s：%s", outputDirectory.c_str(), strerror(errno));
        return false;
    }
    removeOldOutput(outputDirectory);
    muxerPtr = std::make_unique<TsMuxer>(parameterSets);
    LOGI(kTag, "输出到 %s，目标分片 %d ms，列表里保留 %d 个分片", outputDirectory.c_str(), requestedTargetDurationMs,
         windowSegmentCount);
    return true;
}

std::string HlsSegmenter::getSegmentPath(int64_t sequenceNumber) const {
    return outputDirectory + "/seg" + std::to_string(sequenceNumber) + ".ts";
}

bool HlsSegmenter::writeAccessUnit(const TimedAccessUnit &timedUnit) {
    if (hasReceivedAnyUnit) {
        lastFrameDurationUs = timedUnit.ptsUs - lastPtsUs; // close() 时估算最后一个分片的时长用
    }
    hasReceivedAnyUnit = true;
    lastPtsUs = timedUnit.ptsUs;
    const bool isKeyFrame = timedUnit.accessUnit.isKeyFrame;
    if (!segmentFilePtr) {
        if (!isKeyFrame) {
            return true; // 第一个分片也要从关键帧开始，之前的帧丢掉
        }
        if (!startSegment(timedUnit)) {
            return false;
        }
    } else if (isKeyFrame && timedUnit.ptsUs - currentSegmentStartPtsUs >= targetDurationUs) {
        // 分片时长 = 下一个分片第一帧的 PTS - 这个分片第一帧的 PTS
        if (!finishCurrentSegment(timedUnit.ptsUs) || !startSegment(timedUnit)) {
            return false;
        }
    }
    std::vector<uint8_t> tsBytes;
    muxerPtr->writeVideoAccessUnit(timedUnit.accessUnit, timedUnit.ptsUs * 90 / 1000, true, tsBytes);
    if (fwrite(tsBytes.data(), 1, tsBytes.size(), segmentFilePtr.get()) != tsBytes.size()) {
        LOGE(kTag, "写分片失败");
        return false;
    }
    return true;
}

bool HlsSegmenter::startSegment(const TimedAccessUnit &firstUnit) {
    currentSegment = SegmentInfo();
    currentSegment.sequenceNumber = nextSequenceNumber++;
    currentSegment.boardWallClockMs = firstUnit.boardWallClockMs;
    currentSegmentStartPtsUs = firstUnit.ptsUs;
    const std::string segmentPath = getSegmentPath(currentSegment.sequenceNumber);
    segmentFilePtr.reset(fopen(segmentPath.c_str(), "wb"));
    if (!segmentFilePtr) {
        LOGE(kTag, "打不开 %s", segmentPath.c_str());
        return false;
    }
    // 每个分片开头都写 PAT、PMT：播放器可以从任何一个分片开始解
    std::vector<uint8_t> tsBytes;
    muxerPtr->writePatAndPmt(tsBytes);
    return fwrite(tsBytes.data(), 1, tsBytes.size(), segmentFilePtr.get()) == tsBytes.size();
}

bool HlsSegmenter::finishCurrentSegment(int64_t endPtsUs) {
    // 分片写完才放进列表：列表里出现的分片一定是完整的，所以分片本身不用 rename
    segmentFilePtr.reset();
    currentSegment.durationUs = endPtsUs - currentSegmentStartPtsUs;
    playlistSegments.push_back(currentSegment);
    ++finishedSegmentCount;
    while (static_cast<int>(playlistSegments.size()) > windowSegmentCount) {
        playlistSegments.pop_front();
    }
    if (!rewritePlaylist()) {
        return false;
    }
    const int64_t removableSequenceNumber =
        playlistSegments.front().sequenceNumber - kExtraKeptSegmentCount - 1;
    if (removableSequenceNumber >= 0) {
        std::remove(getSegmentPath(removableSequenceNumber).c_str());
    }
    return true;
}

bool HlsSegmenter::rewritePlaylist() {
    // TARGETDURATION ≥ 每个 EXTINF 四舍五入后的值（RFC 8216 4.3.3.1，推断：没打开原文核对）
    long targetDurationSeconds = 1;
    for (const SegmentInfo &segment : playlistSegments) {
        targetDurationSeconds = std::max(targetDurationSeconds, std::lround(segment.durationUs / 1e6));
    }
    std::string playlistText = "#EXTM3U\n#EXT-X-VERSION:3\n";
    playlistText += "#EXT-X-TARGETDURATION:" + std::to_string(targetDurationSeconds) + "\n";
    playlistText += "#EXT-X-MEDIA-SEQUENCE:" + std::to_string(playlistSegments.front().sequenceNumber) + "\n";
    for (const SegmentInfo &segment : playlistSegments) {
        char extinfLine[64];
        snprintf(extinfLine, sizeof(extinfLine), "#EXTINF:%.3f,\n", segment.durationUs / 1e6);
        playlistText += "#EXT-X-PROGRAM-DATE-TIME:" + formatProgramDateTime(segment.boardWallClockMs) + "\n";
        playlistText += extinfLine;
        playlistText += "seg" + std::to_string(segment.sequenceNumber) + ".ts\n";
    }
    // 先写临时文件再 rename：rename 在同一个文件系统里是原子的，播放器不会读到写了一半的列表
    const std::string playlistPath = outputDirectory + "/" + kPlaylistFileName;
    const std::string temporaryPath = playlistPath + ".tmp";
    {
        FilePtr filePtr(fopen(temporaryPath.c_str(), "wb"));
        if (!filePtr || fwrite(playlistText.data(), 1, playlistText.size(), filePtr.get()) != playlistText.size()) {
            LOGE(kTag, "写 %s 失败", temporaryPath.c_str());
            return false;
        }
    }
    if (std::rename(temporaryPath.c_str(), playlistPath.c_str()) != 0) {
        LOGE(kTag, "rename 失败：%s", strerror(errno));
        return false;
    }
    return true;
}

void HlsSegmenter::close() {
    if (segmentFilePtr) {
        finishCurrentSegment(lastPtsUs + lastFrameDurationUs);
    }
}
