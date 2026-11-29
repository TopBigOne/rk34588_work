#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
}

// libavcodec 的句柄包成 unique_ptr：free 函数都要“指针的地址”，所以删除器里取一次地址
struct AVCodecContextDeleter {
    void operator()(AVCodecContext *codecContext) const { avcodec_free_context(&codecContext); }
};
using AVCodecContextPtr = std::unique_ptr<AVCodecContext, AVCodecContextDeleter>;

struct AVFrameDeleter {
    void operator()(AVFrame *frame) const { av_frame_free(&frame); }
};
using AVFramePtr = std::unique_ptr<AVFrame, AVFrameDeleter>;

struct AVPacketDeleter {
    void operator()(AVPacket *packet) const { av_packet_free(&packet); }
};
using AVPacketPtr = std::unique_ptr<AVPacket, AVPacketDeleter>;

enum class X264RateControl {
    Cbr,   // bit_rate + rc_max_rate = bit_rate + rc_buffer_size = 1 秒：用 VBV 把码率卡在目标附近
    Vbr,   // bit_rate（x264 的 ABR）+ rc_max_rate = target × 17/16，和 MPP VBR 的上限一样
    FixQp, // x264 的 qp 选项
};

struct X264EncoderConfig {
    std::string codecName = "libx264"; // Mac 测试用 h264_videotoolbox（Mac 上的 FFmpeg 没有 libx264）
    int width = 1920;
    int height = 1080;
    int fps = 30;
    X264RateControl rateControl = X264RateControl::Cbr;
    int targetBps = 4 * 1000 * 1000;
    int gopFrameCount = 60;
    int fixedQp = 28;
    std::string presetName = "veryfast";
    int threadCount = 0; // 0 = 让 x264 按核数自己定
};

struct X264EncodedPacket {
    std::vector<uint8_t> data;
    int64_t frameIndex = -1; // 包的 pts（时间基 1/fps，所以就是第几帧）
    bool isKeyFrame = false;
    int qp = -1; // AV_PKT_DATA_QUALITY_STATS 里的 quality ÷ FF_QP2LAMBDA；没有就是 -1
};

// 调用顺序对照 FFmpeg doc/examples/encode_video.c：
// avcodec_find_encoder_by_name → 设参数 → avcodec_open2 → (avcodec_send_frame → avcodec_receive_packet 直到 EAGAIN)×N
// → avcodec_send_frame(nullptr) → avcodec_receive_packet 直到 EOF
class X264Encoder {
public:
    bool init(const X264EncoderConfig &requestedConfig);

    // 送一帧紧凑排布的 NV12（width × height × 3/2 字节），把这时能取到的包都追加进 encodedPackets（0～多个：x264 有延迟）。
    // nv12Data == nullptr：送“结束”，把编码器里剩下的包全取出来
    bool encode(const uint8_t *nv12Data, int64_t frameIndex, std::vector<X264EncodedPacket> &encodedPackets);

private:
    bool receiveAvailablePackets(std::vector<X264EncodedPacket> &encodedPackets);

    X264EncoderConfig config;
    AVCodecContextPtr codecContextPtr;
    AVFramePtr framePtr;
    AVPacketPtr packetPtr;
};
