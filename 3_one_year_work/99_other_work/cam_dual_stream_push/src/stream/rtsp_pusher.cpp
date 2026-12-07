// 参照 N5 storage/mp4_file_writer.cpp 写的。和写 MP4 文件的区别：
// 1. 格式名用 "rtsp"：封装器把每帧打成 RTP 包，通过 RTSP 连接发给服务器
// 2. 不调 avio_open：写文件时 pb（AVIOContext）是我们打开的文件；RTSP 封装器在 write_header 里自己连服务器，pb 不用
// 3. 每个上下文只有一路视频，不需要按 dts 交错排队，用 av_write_frame（不用 av_interleaved_write_frame）
// 4. close 时 av_write_trailer 的作用是发 TEARDOWN，不是写索引
#include "stream/rtsp_pusher.h"

#include <algorithm>

#include "common/log.h"

static const char *const kTag = "RtspPusher";
// 我们给 pts 用的时间单位：1/90000 秒。RTSP 封装器写头时会把 videoStream->time_base 定成它要的（H.264 的 RTP 时钟也是 90 kHz），
// 写帧前用 av_packet_rescale_ts 从这个单位换算过去
static constexpr AVRational kInputTimeBase = {1, 90000};

bool RtspPusher::open(const std::string &requestedUrl, int width, int height,
                      const std::vector<uint8_t> &spsPpsAnnexB) {
    if (isOpen()) {
        LOGE(kTag, "%s 还没 close，不能再 open", url.c_str());
        return false;
    }
    if (spsPpsAnnexB.empty()) {
        LOGE(kTag, "没有 SPS/PPS，生成不了 SDP");
        return false;
    }
    url = requestedUrl;
    lastPtsIn90kHz = -1;
    writtenBytes = 0;
    writtenFrameCount = 0;
    // 初始化 FFmpeg 的网络模块（在某些平台上初始化 socket 库、TLS）。可以重复调用
    avformat_network_init();

    // 第 1 步 输出上下文。第 3 个参数是格式名 "rtsp"：按名字选封装器，不按 URL 猜
    AVFormatContext *rawOutputContext = nullptr;
    int ret = avformat_alloc_output_context2(&rawOutputContext, nullptr, "rtsp", url.c_str());
    if (ret < 0) {
        LOGE(kTag, "%s：alloc_output_context2 失败：%s", url.c_str(), convertFfmpegErrorToString(ret).c_str());
        return false;
    }
    outputContextPtr.reset(rawOutputContext);

    // 第 2 步 加一路视频，填编码参数。codecpar 描述"这路流是什么"，不包含编码器本身（编码由 MPP 做完了）
    videoStream = avformat_new_stream(outputContextPtr.get(), nullptr);
    if (videoStream == nullptr) {
        LOGE(kTag, "%s：new_stream 失败", url.c_str());
        outputContextPtr.reset();
        return false;
    }
    AVCodecParameters *codecParameters = videoStream->codecpar;
    codecParameters->codec_type = AVMEDIA_TYPE_VIDEO;
    codecParameters->codec_id = AV_CODEC_ID_H264;
    codecParameters->width = width;
    codecParameters->height = height;
    // extradata 必须用 av_malloc 系列分配：释放上下文时 FFmpeg 用 av_free 释放它。
    // 末尾多留 AV_INPUT_BUFFER_PADDING_SIZE（64）个 0：FFmpeg 的解析代码可能一次多读几个字节，留空防越界
    const size_t extradataSizeBytes = spsPpsAnnexB.size();
    codecParameters->extradata = static_cast<uint8_t *>(av_mallocz(extradataSizeBytes + AV_INPUT_BUFFER_PADDING_SIZE));
    if (codecParameters->extradata == nullptr) {
        outputContextPtr.reset();
        return false;
    }
    std::copy(spsPpsAnnexB.begin(), spsPpsAnnexB.end(), codecParameters->extradata);
    codecParameters->extradata_size = static_cast<int>(extradataSizeBytes);
    videoStream->time_base = kInputTimeBase; // 只是建议，写头时封装器会改成它要的

    // 第 3 步 写头：连上服务器，发 ANNOUNCE（带 SDP）、SETUP、RECORD。
    // rtsp_transport=tcp：RTP 包走 RTSP 这条 TCP 连接（interleaved，每个包前面加 4 字节的 $ 头），不另开 UDP 端口，不会丢包
    AVDictionary *options = nullptr;
    av_dict_set(&options, "rtsp_transport", "tcp", 0);
    ret = avformat_write_header(outputContextPtr.get(), &options);
    av_dict_free(&options);
    if (ret < 0) {
        LOGE(kTag, "%s：连不上或服务器拒绝推流：%s（流媒体服务器起来了吗？）", url.c_str(),
             convertFfmpegErrorToString(ret).c_str());
        outputContextPtr.reset(); // 头没写成功：不能调 av_write_trailer，直接释放
        videoStream = nullptr;
        return false;
    }
    packetPtr = allocateAvPacket();
    if (!packetPtr) {
        close();
        return false;
    }
    LOGI(kTag, "开始推流 %s（H.264 %dx%d，time_base 1/%d）", url.c_str(), width, height, videoStream->time_base.den);
    return true;
}

bool RtspPusher::writeFrame(const EncodedPacket &encodedPacket, int64_t ptsIn90kHz) {
    if (!isOpen()) {
        LOGE(kTag, "还没 open");
        return false;
    }
    if (encodedPacket.data.empty()) {
        return true;
    }
    if (ptsIn90kHz <= lastPtsIn90kHz) {
        LOGW(kTag, "%s：pts %lld 不大于上一帧 %lld，丢掉", url.c_str(), static_cast<long long>(ptsIn90kHz),
             static_cast<long long>(lastPtsIn90kHz));
        return true;
    }

    // AVPacket 只借用 encodedPacket 的数据（不拷贝）：data 指过去，buf 为空表示"不是引用计数的数据"。
    // av_write_frame 是同步的：返回时 RTP 包已经发出去（写进 socket），之后 encodedPacket 被改掉也没关系
    AVPacket *packet = packetPtr.get();
    av_packet_unref(packet);
    packet->data = const_cast<uint8_t *>(encodedPacket.data.data());
    packet->size = static_cast<int>(encodedPacket.data.size());
    packet->stream_index = videoStream->index;
    packet->pts = ptsIn90kHz;
    packet->dts = ptsIn90kHz; // 没有 B 帧：解码顺序 = 显示顺序，dts = pts
    packet->duration = lastPtsIn90kHz >= 0 ? ptsIn90kHz - lastPtsIn90kHz : 0;
    packet->flags = encodedPacket.isKeyFrame ? AV_PKT_FLAG_KEY : 0;
    // 把 pts / dts / duration 从 1/90000 换算成 videoStream->time_base（写头后封装器定的）
    av_packet_rescale_ts(packet, kInputTimeBase, videoStream->time_base);

    const int ret = av_write_frame(outputContextPtr.get(), packet);
    // 数据是借来的：发完把指针摘掉，下次 av_packet_unref 时不会去释放不属于它的内存
    packet->data = nullptr;
    packet->size = 0;
    if (ret < 0) {
        LOGE(kTag, "%s：第 %d 帧发送失败：%s（服务器断开了？）", url.c_str(), writtenFrameCount,
             convertFfmpegErrorToString(ret).c_str());
        return false;
    }
    lastPtsIn90kHz = ptsIn90kHz;
    writtenBytes += static_cast<int64_t>(encodedPacket.data.size());
    ++writtenFrameCount;
    return true;
}

bool RtspPusher::close() {
    if (!isOpen()) {
        return true;
    }
    // RTSP 封装器的 trailer：发 TEARDOWN，告诉服务器"推完了"，服务器马上删掉这路流（不用等超时）
    const int ret = av_write_trailer(outputContextPtr.get());
    outputContextPtr.reset();
    videoStream = nullptr;
    packetPtr.reset();
    if (ret < 0) {
        LOGW(kTag, "%s：TEARDOWN 失败（连接已经断了？）：%s", url.c_str(), convertFfmpegErrorToString(ret).c_str());
        return false;
    }
    LOGI(kTag, "结束推流 %s：%d 帧，%lld 字节", url.c_str(), writtenFrameCount, static_cast<long long>(writtenBytes));
    return true;
}
