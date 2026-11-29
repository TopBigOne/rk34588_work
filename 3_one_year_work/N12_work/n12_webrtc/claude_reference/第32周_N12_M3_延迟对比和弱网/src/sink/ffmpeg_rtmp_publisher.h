// 用 FFmpeg libavformat 推 RTMP（FLV 封装）。N11 没写，这里按“会用就行”的原则直接用库：
// avformat_alloc_output_context2("flv") → avio_open2(rtmp://...) → write_header → 每帧 av_write_frame
#pragma once

#include <cstdint>
#include <string>

#include "source/access_unit_source.h"

struct AVFormatContext;
struct AVStream;

class FfmpegRtmpPublisher {
public:
    FfmpegRtmpPublisher() = default;
    ~FfmpegRtmpPublisher();
    FfmpegRtmpPublisher(const FfmpegRtmpPublisher &) = delete;
    FfmpegRtmpPublisher &operator=(const FfmpegRtmpPublisher &) = delete;

    // 连服务器、发 FLV 头（含 SPS/PPS）。失败返回 false，可以 close 后再 open 重连
    bool open(const std::string &requestedUrl, const ParameterSets &parameterSets);
    // ptsMs：从 0 开始的毫秒。没有 B 帧，DTS = PTS
    bool writeAccessUnit(const AccessUnit &accessUnit, int64_t ptsMs);
    void close();
    bool isOpen() const { return formatContext != nullptr; }

private:
    AVFormatContext *formatContext = nullptr;
    AVStream *videoStream = nullptr;
    ParameterSets savedParameterSets;
};
