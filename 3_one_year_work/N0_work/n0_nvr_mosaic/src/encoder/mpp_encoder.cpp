//
// Created by DEV on 2026/11/26.
//

#include "mpp_encoder.h"

#include "common/log.h"
#include "decoder/mpp_decoder.h"
#include <utility>
static const char* kTag = "MppEncoder";

// 设置一项 int 参数，失败就 return false。只在 init 里用
#define SET_CFG_S32(key, value) MPP_CHECK(mpp_enc_cfg_set_s32(encoderCfg, key, value), false)


bool MppEncoder::init(const EncoderConfig& reqConfig) {
    if (encoderCtx) {
        LOGE(kTag, "init 只能调用一次");
        return false;
    }

    this->config = reqConfig;
    // step 1:
    MPP_CHECK(mpp_create(&encoderCtx, &encoderApi), false);
    MppPollType outputTimeout = MPP_POLL_BLOCK;
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_SET_OUTPUT_TIMEOUT, &outputTimeout), false);

    // step 2:
    MPP_CHECK(mpp_init(encoderCtx, MPP_CTX_ENC, config.codingType), false);
    MPP_CHECK(mpp_enc_cfg_init(&encoderCfg), false);
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_CFG, encoderCfg), false);

    // step 3:
    // 第 3 步 prep：输入画面的宽高、stride、格式。stride 必须和输入 buffer 的实际排布一致
    horStride = config.horStride > 0 ? config.horStride : ALIGN(config.width, 16);
    verStride = config.verStride > 0 ? config.verStride : ALIGN(config.height, 16);
    SET_CFG_S32("prep:width", config.width);
    SET_CFG_S32("prep:height", config.height);
    SET_CFG_S32("prep:hor_stride", horStride);
    SET_CFG_S32("prep:ver_stride", verStride);
    SET_CFG_S32("prep:format", MPP_FMT_YUV420SP);

    // 第 4 步 rc：码率控制。输入、输出帧率一样（flex = 0 表示固定帧率），码率在目标值上下浮动
    SET_CFG_S32("rc:mode", config.rcMode);
    SET_CFG_S32("rc:fps_in_flex", 0);
    SET_CFG_S32("rc:fps_in_num", config.fps);
    SET_CFG_S32("rc:fps_in_denom", 1);
    SET_CFG_S32("rc:fps_out_flex", 0);
    SET_CFG_S32("rc:fps_out_num", config.fps);
    SET_CFG_S32("rc:fps_out_denom", 1);
    const int bpsMin = config.rcMode == MPP_ENC_RC_MODE_CBR ? config.bps * 15 / 16 : config.bps / 16;
    SET_CFG_S32("rc:bps_target", config.bps);
    SET_CFG_S32("rc:bps_max", config.bps * 17 / 16);
    SET_CFG_S32("rc:bps_min", bpsMin);
    SET_CFG_S32("rc:gop", config.gop);

    // 第 5 步 codec：编码格式。h264:* 只对 H.264 有效；H.265 的 profile、level 不设置就用默认值
    SET_CFG_S32("codec:type", config.codingType);
    if (config.codingType == MPP_VIDEO_CodingAVC) {
        SET_CFG_S32("h264:profile", 100); // 100 = High profile
        SET_CFG_S32("h264:cabac_en", 1);
        SET_CFG_S32("h264:cabac_idc", 0);
    }
    // step 6:
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_CFG, encoderCfg), false);
    // MPP_ENC_HEADER_MODE_EACH_IDR：字面意思是"每个 IDR 帧前都带一份码流头（VPS/SPS/PPS）"。
    // 作用：推流时客户端从任意一个 I 帧开始拉流也能解。
    // 第 1 帧不会和 getHeader 写的那份重复：MPP_ENC_GET_HDR_SYNC 会记下"头已被取走"，
    // 第 1 个 IDR 就不再带头（mpp_enc_impl.cpp:1007、:1540）。2026-12-08 实测：31 个 IDR，各带一份头
    MppEncHeaderMode headerMode = MPP_ENC_HEADER_MODE_EACH_IDR;
    MPP_CHECK((encoderApi->control(encoderCtx, MPP_ENC_SET_HEADER_MODE, &headerMode)), false);
    return true;
}

bool MppEncoder::getHeader(std::vector<uint8_t>& header) {
    // 第 1 步 准备一块空间，给编码器写码流头
    // headerBuffer：我们自己申请的一块临时内存，64 KB，编码器把码流头拷到这里。
    // 大小合不合适：码流头（H.264 是 SPS + PPS，H.265 多一个 VPS）一般只有几十到一百多字节（2026-12-08
    // 上板实测 H.265 是 83 字节），64 KB 是留足余量，不会不够。它是局部变量，函数返回就释放，
    // 每路编码器启动时只调用一次，所以 NVR、IPC 里开多路也不会长期占内存；真正留下来的只有 header 里那几十字节
    std::vector<uint8_t> headerBuffer(64 * 1024);
    MppPacket packet = nullptr;
    // mpp_packet_init：把我们的内存包装成 MppPacket（只记下地址和大小，不拷贝、不另外申请内存），
    // 所以 headerBuffer 必须活得比 packet 久：packetPtr 后定义、先析构，满足这个要求
    MPP_CHECK(mpp_packet_init(&packet, headerBuffer.data(), headerBuffer.size()), false);
    MppPacketPtr packetPtr(packet);
    // 有效数据长度清 0：init 后 length 默认等于整块大小，清 0 表示"里面还没有数据"，编码器从开头往里写
    mpp_packet_set_length(packetPtr.get(), 0);

    // 第 2 步 让编码器把码流头写进 packet
    // MPP_ENC_GET_HDR_SYNC：control 命令，字面意思是"同步地取码流头（header）"。
    // 编码器按前面 MPP_ENC_SET_CFG 设好的参数生成 VPS/SPS/PPS，拷进我们给的 packet，
    // control 返回时数据已经拷完（这就是 SYNC 的意思），线程安全。必须在 SET_CFG 之后调用。
    // 解决的问题：解码器要先拿到 SPS/PPS（宽高、profile 等）才能解后面的帧，所以码流文件开头要先写一份；
    // 以后做 RTSP 时，SDP 里也要放它。
    // 为什么不用旧命令 MPP_ENC_GET_EXTRA_INFO：旧命令返回的是 MPP 内部的 packet，多线程时可能
    // 正被别的 control 改写，不安全，官方文档标为不推荐（见《MPP 开发参考》3.5.2 节 MPP_ENC_GET_HDR_SYNC 一条）
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_HDR_SYNC, packetPtr.get()), false);

    // 第 3 步 把有效的那几十字节拷进 header（pos 是数据开头，length 是编码器写进去的字节数）
    const uint8_t* headerStart = static_cast<const uint8_t*>(mpp_packet_get_pos(packetPtr.get()));
    header.assign(headerStart, headerStart + mpp_packet_get_length(packetPtr.get()));
    return true;
}

bool MppEncoder::encode(MppBuffer frameBuffer, EncodedPacket& packet, bool isInputEos) {
    packet.data.clear();
    packet.isEos      = false;
    packet.isKeyFrame = false;
    // step 1:
    MppFrame frame;
    MPP_CHECK(mpp_frame_init(&frame), false);
    MppFramePtr framePtr(frame);
    auto f = framePtr.get();
    mpp_frame_set_width(f, config.width);
    mpp_frame_set_height(f, config.height);
    mpp_frame_set_ver_stride(f, verStride);
    mpp_frame_set_hor_stride(f, horStride);
    mpp_frame_set_fmt(f, MPP_FMT_YUV420SP);
    mpp_frame_set_eos(f, isInputEos ? 1 : 0);
    mpp_frame_set_buffer(f, isInputEos ? nullptr : frameBuffer);

    // step 2:
    MPP_CHECK(encoderApi->encode_put_frame(encoderCtx, f), false);
    framePtr.reset(); // 释放
    // step 3:
    MppPacket encodePacket = nullptr;
    MPP_CHECK(encoderApi->encode_get_packet(encoderCtx, &encodePacket), false);
    if (!encodePacket) {
        return true;
    }
    MppPacketPtr packetPtr(encodePacket);
    packet.isEos        = mpp_packet_get_eos(packetPtr.get());
    const size_t length = mpp_packet_get_length(packetPtr.get());
    if (length > 0) {
        RK_S32 isIntra = 0;
        if (mpp_packet_has_meta(packetPtr.get())) {
            auto mppPacketMeta = mpp_packet_get_meta(packetPtr.get());
            mpp_meta_get_s32(mppPacketMeta, KEY_OUTPUT_INTRA, &isIntra);
        }
        packet.isKeyFrame = isIntra;
        const uint8_t * packetStart = static_cast<uint8_t*>(mpp_packet_get_pos(packetPtr.get()));
        packet.data.assign(packetStart, packetStart + length);
    }
    return true;
}

MppEncoder::~MppEncoder() {
    if (encoderCfg) {
        mpp_enc_cfg_deinit(encoderCfg);
    }
    if (encoderCtx) {
        mpp_destroy(encoderCtx);
    }
}
