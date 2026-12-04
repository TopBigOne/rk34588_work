#include "encoder/x264_encoder.h"

#include <cstring>

extern "C" {
#include <libavutil/error.h>
#include <libavutil/opt.h>
}

#include "common/log.h"

static const char *const kTag = "X264Encoder";

static std::string getAvErrorText(int errorCode) {
    char errorText[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(errorCode, errorText, sizeof(errorText));
    return errorText;
}

bool X264Encoder::init(const X264EncoderConfig &requestedConfig) {
    config = requestedConfig;
    const bool isLibx264 = config.codecName == "libx264";

    // 第 1 步 按名字找编码器。板子上的 libavcodec 带不带 libx264：sysroot 那份带（编译配置里有 --enable-libx264），板子推断一样
    const AVCodec *codec = avcodec_find_encoder_by_name(config.codecName.c_str());
    if (codec == nullptr) {
        LOGE(kTag, "找不到编码器 %s（ffmpeg -encoders | grep 264 看看）", config.codecName.c_str());
        return false;
    }
    codecContextPtr.reset(avcodec_alloc_context3(codec));
    if (!codecContextPtr) {
        LOGE(kTag, "avcodec_alloc_context3 失败");
        return false;
    }
    AVCodecContext *codecContext = codecContextPtr.get();

    // 第 2 步 画面和时间：时间基 1/fps，pts 就直接用帧号
    codecContext->width = config.width;
    codecContext->height = config.height;
    codecContext->pix_fmt = AV_PIX_FMT_NV12; // libx264 直接收 NV12（推断，上板 ffmpeg -h encoder=libx264 确认）
    codecContext->time_base = AVRational{1, config.fps};
    codecContext->framerate = AVRational{config.fps, 1};
    codecContext->gop_size = config.gopFrameCount;
    codecContext->max_b_frames = 0; // 和 MPP 一样只有 I / P，比的才是同一种参考结构
    codecContext->thread_count = config.threadCount;

    // 第 3 步 码控
    switch (config.rateControl) {
    case X264RateControl::Cbr:
        codecContext->bit_rate = config.targetBps;
        codecContext->rc_max_rate = config.targetBps;
        codecContext->rc_buffer_size = config.targetBps; // VBV 缓冲 1 秒
        break;
    case X264RateControl::Vbr:
        codecContext->bit_rate = config.targetBps;
        codecContext->rc_max_rate = config.targetBps / 16 * 17;
        codecContext->rc_buffer_size = config.targetBps;
        break;
    case X264RateControl::FixQp:
        if (isLibx264) {
            av_opt_set_int(codecContext->priv_data, "qp", config.fixedQp, 0);
        } else {
            codecContext->global_quality = config.fixedQp; // 只在 Mac 测试时走到
        }
        break;
    }

    // 第 4 步 x264 自己的选项：preset；关掉场景切换插 I 帧，让 I 帧只按 GOP 出现，和 MPP 一样
    if (isLibx264) {
        int ret = av_opt_set(codecContext->priv_data, "preset", config.presetName.c_str(), 0);
        if (ret < 0) {
            LOGE(kTag, "preset %s 设不进去：%s", config.presetName.c_str(), getAvErrorText(ret).c_str());
            return false;
        }
        av_opt_set(codecContext->priv_data, "x264-params", "scenecut=0", 0);
        codecContext->keyint_min = config.gopFrameCount;
    }

    // 第 5 步 打开编码器。没设 AV_CODEC_FLAG_GLOBAL_HEADER：SPS / PPS 放在码流里（每个 I 帧前），裸 .h264 能直接播
    int ret = avcodec_open2(codecContext, codec, nullptr);
    if (ret < 0) {
        LOGE(kTag, "avcodec_open2 失败：%s", getAvErrorText(ret).c_str());
        return false;
    }

    // 第 6 步 一个可复用的 AVFrame（按编码器要的对齐分配）和一个 AVPacket
    framePtr.reset(av_frame_alloc());
    packetPtr.reset(av_packet_alloc());
    if (!framePtr || !packetPtr) {
        LOGE(kTag, "av_frame_alloc / av_packet_alloc 失败");
        return false;
    }
    framePtr->format = AV_PIX_FMT_NV12;
    framePtr->width = config.width;
    framePtr->height = config.height;
    ret = av_frame_get_buffer(framePtr.get(), 0);
    if (ret < 0) {
        LOGE(kTag, "av_frame_get_buffer 失败：%s", getAvErrorText(ret).c_str());
        return false;
    }
    LOGI(kTag, "%s 打开：%dx%d %dfps，preset %s，码率 %d，GOP %d，线程 %d", config.codecName.c_str(), config.width,
         config.height, config.fps, config.presetName.c_str(), config.targetBps, config.gopFrameCount,
         codecContext->thread_count);
    return true;
}

bool X264Encoder::encode(const uint8_t *nv12Data, int64_t frameIndex, std::vector<X264EncodedPacket> &encodedPackets) {
    AVFrame *sendFrame = nullptr;
    if (nv12Data != nullptr) {
        // 编码器可能还拿着上一帧的 buffer（引用计数 > 1），先确保能写，不行就换一块新的
        int ret = av_frame_make_writable(framePtr.get());
        if (ret < 0) {
            LOGE(kTag, "av_frame_make_writable 失败：%s", getAvErrorText(ret).c_str());
            return false;
        }
        // 紧凑排布 → AVFrame：每行 width 字节，AVFrame 的每行占 linesize 字节
        const uint8_t *sourceRow = nv12Data;
        for (int row = 0; row < config.height; ++row) {
            memcpy(framePtr->data[0] + static_cast<size_t>(row) * framePtr->linesize[0], sourceRow, config.width);
            sourceRow += config.width;
        }
        for (int row = 0; row < config.height / 2; ++row) {
            memcpy(framePtr->data[1] + static_cast<size_t>(row) * framePtr->linesize[1], sourceRow, config.width);
            sourceRow += config.width;
        }
        framePtr->pts = frameIndex;
        sendFrame = framePtr.get();
    }

    // 每次送完都把能取的包取空，所以 send 不会遇到 EAGAIN
    const int ret = avcodec_send_frame(codecContextPtr.get(), sendFrame);
    if (ret < 0) {
        LOGE(kTag, "avcodec_send_frame 失败：%s", getAvErrorText(ret).c_str());
        return false;
    }
    return receiveAvailablePackets(encodedPackets);
}

bool X264Encoder::receiveAvailablePackets(std::vector<X264EncodedPacket> &encodedPackets) {
    while (true) {
        const int ret = avcodec_receive_packet(codecContextPtr.get(), packetPtr.get());
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return true; // EAGAIN = 要再送帧才有包；EOF = 冲刷完了
        }
        if (ret < 0) {
            LOGE(kTag, "avcodec_receive_packet 失败：%s", getAvErrorText(ret).c_str());
            return false;
        }
        X264EncodedPacket encodedPacket;
        encodedPacket.data.assign(packetPtr->data, packetPtr->data + packetPtr->size);
        encodedPacket.frameIndex = packetPtr->pts;
        encodedPacket.isKeyFrame = (packetPtr->flags & AV_PKT_FLAG_KEY) != 0;
#if FF_API_BUFFER_SIZE_T
        int sideDataSizeBytes = 0;
#else
        size_t sideDataSizeBytes = 0;
#endif
        // libx264 把每帧的 QP 写在这里：前 4 字节是 quality（= QP × FF_QP2LAMBDA，小端 int32）
        const uint8_t *qualityStats =
            av_packet_get_side_data(packetPtr.get(), AV_PKT_DATA_QUALITY_STATS, &sideDataSizeBytes);
        if (qualityStats != nullptr && sideDataSizeBytes >= 4) {
            int32_t quality = 0;
            memcpy(&quality, qualityStats, sizeof(quality));
            encodedPacket.qp = quality / FF_QP2LAMBDA;
        }
        encodedPackets.push_back(std::move(encodedPacket));
        av_packet_unref(packetPtr.get());
    }
}
