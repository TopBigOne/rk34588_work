#include "sink/ffmpeg_rtmp_publisher.h"

#include <cstring>
#include <vector>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
}

#include "common/log.h"
#include "source/h264_sps_parser.h"

static const char *kTag = "RtmpPublisher";

namespace {

std::string describeFfmpegError(int errorCode) {
    char errorText[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(errorCode, errorText, sizeof(errorText));
    return errorText;
}

void appendAnnexBNal(std::vector<uint8_t> &output, const std::vector<uint8_t> &nal) {
    static constexpr uint8_t kStartCode[] = {0, 0, 0, 1};
    output.insert(output.end(), std::begin(kStartCode), std::end(kStartCode));
    output.insert(output.end(), nal.begin(), nal.end());
}

} // namespace

FfmpegRtmpPublisher::~FfmpegRtmpPublisher() { close(); }

bool FfmpegRtmpPublisher::open(const std::string &requestedUrl, const ParameterSets &parameterSets) {
    close();
    savedParameterSets = parameterSets;
    int ret = avformat_alloc_output_context2(&formatContext, nullptr, "flv", requestedUrl.c_str());
    if (ret < 0 || !formatContext) {
        LOGE(kTag, "avformat_alloc_output_context2：%s", describeFfmpegError(ret).c_str());
        return false;
    }
    videoStream = avformat_new_stream(formatContext, nullptr);
    if (!videoStream) {
        close();
        return false;
    }
    videoStream->time_base = AVRational{1, 1000}; // FLV 的时间戳单位就是毫秒
    AVCodecParameters *codecParameters = videoStream->codecpar;
    codecParameters->codec_type = AVMEDIA_TYPE_VIDEO;
    codecParameters->codec_id = AV_CODEC_ID_H264;
    // 宽高必须填：FFmpeg 4.4 写头时检查视频流宽高 > 0，否则 avformat_write_header 返回 EINVAL（2026-11-29 Mac 实测）
    if (!parseH264SpsResolution(parameterSets.sps, codecParameters->width, codecParameters->height)) {
        LOGE(kTag, "SPS 解不出宽高");
        close();
        return false;
    }
    // extradata 给 Annex-B 的 SPS+PPS：FLV 封装器会自己转成 AVCDecoderConfigurationRecord（avcC）
    std::vector<uint8_t> extradata;
    appendAnnexBNal(extradata, parameterSets.sps);
    appendAnnexBNal(extradata, parameterSets.pps);
    codecParameters->extradata = static_cast<uint8_t *>(av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    std::memcpy(codecParameters->extradata, extradata.data(), extradata.size());
    codecParameters->extradata_size = static_cast<int>(extradata.size());

    // rw_timeout：连不上 / 写不动时最多等 3 秒（单位微秒），否则服务器没开时会卡很久
    AVDictionary *ioOptions = nullptr;
    av_dict_set(&ioOptions, "rw_timeout", "3000000", 0);
    ret = avio_open2(&formatContext->pb, requestedUrl.c_str(), AVIO_FLAG_WRITE, nullptr, &ioOptions);
    av_dict_free(&ioOptions);
    if (ret < 0) {
        LOGE(kTag, "连不上 %s：%s", requestedUrl.c_str(), describeFfmpegError(ret).c_str());
        close();
        return false;
    }
    AVDictionary *muxerOptions = nullptr;
    av_dict_set(&muxerOptions, "flvflags", "no_duration_filesize", 0); // 直播：不回头改文件头
    ret = avformat_write_header(formatContext, &muxerOptions);
    av_dict_free(&muxerOptions);
    if (ret < 0) {
        LOGE(kTag, "avformat_write_header：%s", describeFfmpegError(ret).c_str());
        close();
        return false;
    }
    LOGI(kTag, "已连上 %s", requestedUrl.c_str());
    return true;
}

bool FfmpegRtmpPublisher::writeAccessUnit(const AccessUnit &accessUnit, int64_t ptsMs) {
    if (!formatContext) {
        return false;
    }
    std::vector<uint8_t> frameBytes;
    bool hasSps = false;
    for (const auto &nal : accessUnit.nalUnits) {
        hasSps = hasSps || (!nal.empty() && (nal[0] & 0x1F) == 7);
    }
    if (accessUnit.isKeyFrame && !hasSps) {
        appendAnnexBNal(frameBytes, savedParameterSets.sps);
        appendAnnexBNal(frameBytes, savedParameterSets.pps);
    }
    for (const auto &nal : accessUnit.nalUnits) {
        appendAnnexBNal(frameBytes, nal);
    }
    AVPacket *packet = av_packet_alloc();
    if (!packet) {
        return false;
    }
    // 数据还是 Annex-B：extradata 是 Annex-B 时，FLV 封装器写包时自己转成“4 字节长度 + NAL”（推断：FFmpeg 4.4 flvenc.c）
    packet->data = frameBytes.data();
    packet->size = static_cast<int>(frameBytes.size());
    packet->stream_index = videoStream->index;
    packet->pts = ptsMs;
    packet->dts = ptsMs;
    packet->flags = accessUnit.isKeyFrame ? AV_PKT_FLAG_KEY : 0;
    // av_write_frame：不经过交织缓冲（只有一路视频），写完就发，延迟最小
    const int ret = av_write_frame(formatContext, packet);
    av_packet_free(&packet);
    if (ret < 0) {
        LOGE(kTag, "av_write_frame：%s", describeFfmpegError(ret).c_str());
        return false;
    }
    return true;
}

void FfmpegRtmpPublisher::close() {
    if (!formatContext) {
        return;
    }
    if (formatContext->pb) {
        av_write_trailer(formatContext);
        avio_closep(&formatContext->pb);
    }
    avformat_free_context(formatContext);
    formatContext = nullptr;
    videoStream = nullptr;
}
