#include "stream/rtsp_stream_probe.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include "common/log.h"
#include "common/time_utils.h"

static const char *kTag = "RtspProbe";

bool probeRtspStream(const std::string &rtspUrl, int packetCount, RtspStreamInfo &streamInfo) {
    AVDictionary *options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0); // RTP 走 RTSP 那条 TCP 连接（interleaved），不怕 UDP 被挡
    av_dict_set(&options, "stimeout", "5000000", 0);   // 网络读写超时 5 秒（单位微秒，FFmpeg 4.4 的 RTSP 选项名）
    AVFormatContext *formatContext = nullptr;
    const int64_t startUs = getSteadyTimeUs();
    int ret = avformat_open_input(&formatContext, rtspUrl.c_str(), nullptr, &options);
    av_dict_free(&options);
    if (ret < 0) {
        char errorText[AV_ERROR_MAX_STRING_SIZE] = {};
        av_strerror(ret, errorText, sizeof(errorText));
        LOGE(kTag, "打不开 %s：%s", rtspUrl.c_str(), errorText);
        return false;
    }
    bool isOk = avformat_find_stream_info(formatContext, nullptr) >= 0;
    const int videoStreamIndex = isOk ? av_find_best_stream(formatContext, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0) : -1;
    if (videoStreamIndex >= 0) {
        const AVCodecParameters *codecParameters = formatContext->streams[videoStreamIndex]->codecpar;
        streamInfo.codecName = avcodec_get_name(codecParameters->codec_id);
        streamInfo.width = codecParameters->width;
        streamInfo.height = codecParameters->height;
        streamInfo.openMs = static_cast<double>(getSteadyTimeUs() - startUs) / 1000.0;
        AVPacket *packet = av_packet_alloc();
        while (streamInfo.readPacketCount < packetCount && av_read_frame(formatContext, packet) >= 0) {
            if (packet->stream_index == videoStreamIndex) {
                ++streamInfo.readPacketCount;
                streamInfo.keyFrameCount += (packet->flags & AV_PKT_FLAG_KEY) ? 1 : 0;
            }
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
    }
    avformat_close_input(&formatContext);
    return videoStreamIndex >= 0 && streamInfo.readPacketCount == packetCount;
}
