// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/encoder/mpp_encoder.cpp
// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/encoder/mpp_encoder.cpp（再往前是 Day 4）
// 来源：1_base_work/day4_rga/src/encoder/mpp_encoder.cpp（去掉 EOS 处理：直播不排空）
#include "encoder/mpp_encoder.h"

#include "common/mpp_utils.h"

static const char *kTag = "MppEncoder";

#define CHECK(expr) MPP_CHECK(expr, false)
#define CFG_SET(key, value) CHECK(mpp_enc_cfg_set_s32(encoderCfg, key, value))

bool MppEncoder::init(const EncoderConfig &requestedConfig) {
    if (encoderCtx) {
        LOGE(kTag, "init 只能调用一次");
        return false;
    }
    config = requestedConfig;
    const int bpsMin = config.rcMode == MPP_ENC_RC_MODE_CBR ? config.bps * 15 / 16 : config.bps / 16;

    MppPollType outputTimeout = MPP_POLL_BLOCK;
    CHECK(mpp_create(&encoderCtx, &encoderApi));
    CHECK(encoderApi->control(encoderCtx, MPP_SET_OUTPUT_TIMEOUT, &outputTimeout));
    CHECK(mpp_init(encoderCtx, MPP_CTX_ENC, MPP_VIDEO_CodingAVC));
    CHECK(mpp_enc_cfg_init(&encoderCfg));
    CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_CFG, encoderCfg));

    horStride = config.horStride > 0 ? config.horStride : ALIGN(config.width, 16);
    verStride = config.verStride > 0 ? config.verStride : ALIGN(config.height, 16);
    CFG_SET("prep:width", config.width);
    CFG_SET("prep:height", config.height);
    CFG_SET("prep:hor_stride", horStride);
    CFG_SET("prep:ver_stride", verStride);
    CFG_SET("prep:format", MPP_FMT_YUV420SP);
    CFG_SET("prep:rotation", config.rotation);

    CFG_SET("rc:mode", config.rcMode);
    CFG_SET("rc:fps_in_flex", 0);
    CFG_SET("rc:fps_in_num", config.fps);
    CFG_SET("rc:fps_in_denom", 1);
    CFG_SET("rc:fps_out_flex", 0);
    CFG_SET("rc:fps_out_num", config.fps);
    CFG_SET("rc:fps_out_denom", 1);
    CFG_SET("rc:bps_target", config.bps);
    CFG_SET("rc:bps_max", config.bps * 17 / 16);
    CFG_SET("rc:bps_min", bpsMin);
    CFG_SET("rc:gop", config.gop);

    CFG_SET("codec:type", MPP_VIDEO_CodingAVC);
    CFG_SET("h264:profile", config.h264Profile);
    // CABAC 只有 Main 及以上能用；Baseline 必须关
    const bool isCabacAllowed = config.h264Profile >= 77;
    CFG_SET("h264:cabac_en", isCabacAllowed ? 1 : 0);
    CFG_SET("h264:cabac_idc", 0);
    CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_CFG, encoderCfg));

    // 每个 IDR 前都带 SPS/PPS：浏览器中途加入、或者 PLI 之后，拿到 IDR 就能解
    MppEncHeaderMode headerMode = MPP_ENC_HEADER_MODE_EACH_IDR;
    CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_HEADER_MODE, &headerMode));
    LOGI(kTag, "H.264 %dx%d（rotation %d），profile %d，%d bps，%d fps，GOP %d", config.width, config.height,
         config.rotation, config.h264Profile, config.bps, config.fps, config.gop);
    return true;
}

bool MppEncoder::getHeader(std::vector<uint8_t> &header) {
    // mpp_packet_copy 不检查容器大小：SPS/PPS 只有几十字节，64 KB 足够
    std::vector<uint8_t> container(64 * 1024);
    MppPacket rawPacket = nullptr;
    CHECK(mpp_packet_init(&rawPacket, container.data(), container.size()));
    MppPacketPtr packetPtr(rawPacket);
    mpp_packet_set_length(packetPtr.get(), 0); // init 把 length 设成容器大小，要清零
    CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_HDR_SYNC, packetPtr.get()));
    const auto *packetPos = static_cast<const uint8_t *>(mpp_packet_get_pos(packetPtr.get()));
    header.assign(packetPos, packetPos + mpp_packet_get_length(packetPtr.get()));
    return !header.empty();
}

bool MppEncoder::requestIdrFrame() {
    CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_IDR_FRAME, nullptr));
    return true;
}

bool MppEncoder::encode(MppBuffer frameBuffer, EncodedPacket &encodedPacket) {
    encodedPacket.data.clear();
    encodedPacket.isKeyFrame = false;

    MppFrame rawFrame = nullptr;
    CHECK(mpp_frame_init(&rawFrame));
    MppFramePtr framePtr(rawFrame);
    mpp_frame_set_width(framePtr.get(), config.width);
    mpp_frame_set_height(framePtr.get(), config.height);
    mpp_frame_set_hor_stride(framePtr.get(), horStride);
    mpp_frame_set_ver_stride(framePtr.get(), verStride);
    mpp_frame_set_fmt(framePtr.get(), MPP_FMT_YUV420SP);
    mpp_frame_set_buffer(framePtr.get(), frameBuffer);
    CHECK(encoderApi->encode_put_frame(encoderCtx, framePtr.get()));
    framePtr.reset();

    MppPacket rawPacket = nullptr;
    CHECK(encoderApi->encode_get_packet(encoderCtx, &rawPacket));
    if (!rawPacket) {
        return true;
    }
    MppPacketPtr packetPtr(rawPacket);
    const size_t packetLength = mpp_packet_get_length(packetPtr.get());
    if (packetLength == 0) {
        return true;
    }
    RK_S32 isIntra = 0;
    if (mpp_packet_has_meta(packetPtr.get())) {
        mpp_meta_get_s32(mpp_packet_get_meta(packetPtr.get()), KEY_OUTPUT_INTRA, &isIntra);
    }
    encodedPacket.isKeyFrame = isIntra != 0;
    const auto *packetPos = static_cast<const uint8_t *>(mpp_packet_get_pos(packetPtr.get()));
    encodedPacket.data.assign(packetPos, packetPos + packetLength);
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
