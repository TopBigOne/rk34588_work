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
    MppEncHeaderMode headerMode = MPP_ENC_HEADER_MODE_EACH_IDR;
    MPP_CHECK((encoderApi->control(encoderCtx, MPP_ENC_SET_HEADER_MODE, &headerMode)), false);
    return true;
}

bool MppEncoder::getHeader(std::vector<uint8_t>& header) {
    // todo 实际NVR 和IPC项目中，这个head大小，真的合适吗？ 会不会太大？
    std::vector<uint8_t> headerBuffer(64 * 1024);
    MppPacket packet = nullptr;
    MPP_CHECK(mpp_packet_init(&packet, headerBuffer.data(), headerBuffer.size()), false);
    MppPacketPtr packetPtr(packet);
    // 有效长度清0；
    mpp_packet_set_length(packetPtr.get(), 0);
    // todo ：MPP_ENC_GET_HDR_SYNC，这一行是干嘛的，解决了什么问题
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_HDR_SYNC, packetPtr.get()), false);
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
    MppPacket encodePacket;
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
