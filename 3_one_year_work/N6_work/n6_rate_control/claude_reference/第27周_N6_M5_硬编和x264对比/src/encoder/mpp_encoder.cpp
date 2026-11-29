// 复制自 3_one_year_work/N0_work/n0_nvr_mosaic/claude_reference/第02周_N0_M4和M5上板/src/encoder/mpp_encoder.cpp
// 改动：rc 部分拆成 setRateControlCfg()，照 rk_code/external/mpp/test/mpi_enc_test.c 第 326～400 行按码控模式分支；
//       encode() 多读一个 KEY_ENC_AVERAGE_QP
#include "encoder/mpp_encoder.h"

#include "common/log.h"
#include "common/mpp_utils.h"
#include "encoder/mpp_smart_gop_ref.h"

static const char *const kTag = "MppEncoder";

#define SET_CFG_S32(key, value) MPP_CHECK(mpp_enc_cfg_set_s32(encoderCfg, key, value), false)
#define SET_CFG_U32(key, value) MPP_CHECK(mpp_enc_cfg_set_u32(encoderCfg, key, value), false)

bool MppEncoder::init(const EncoderConfig &requestedConfig) {
    if (encoderCtx) {
        LOGE(kTag, "init 只能调用一次");
        return false;
    }
    config = requestedConfig;

    // 第 1 步 创建，取包设成阻塞
    MPP_CHECK(mpp_create(&encoderCtx, &encoderApi), false);
    MppPollType outputTimeout = MPP_POLL_BLOCK;
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_SET_OUTPUT_TIMEOUT, &outputTimeout), false);

    // 第 2 步 初始化成编码器，读出默认配置
    MPP_CHECK(mpp_init(encoderCtx, MPP_CTX_ENC, config.codingType), false);
    MPP_CHECK(mpp_enc_cfg_init(&encoderCfg), false);
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_CFG, encoderCfg), false);

    // 第 3 步 prep：输入画面
    horStride = config.horStride > 0 ? config.horStride : ALIGN(config.width, 16);
    verStride = config.verStride > 0 ? config.verStride : ALIGN(config.height, 16);
    SET_CFG_S32("prep:width", config.width);
    SET_CFG_S32("prep:height", config.height);
    SET_CFG_S32("prep:hor_stride", horStride);
    SET_CFG_S32("prep:ver_stride", verStride);
    SET_CFG_S32("prep:format", MPP_FMT_YUV420SP);

    // 第 4 步 rc：码率控制（本阶段的重点）
    if (!setRateControlCfg()) {
        return false;
    }

    // 第 4.5 步 smart GOP：参考帧结构。refCfgPtr 要活到 MPP_ENC_SET_CFG 之后
    MppEncRefCfgPtr refCfgPtr;
    if (config.isSmartGopEnabled) {
        MppEncRefCfg rawRefCfg = nullptr;
        MPP_CHECK(mpp_enc_ref_cfg_init(&rawRefCfg), false);
        refCfgPtr.reset(rawRefCfg);
        if (!buildSmartGopRefCfg(refCfgPtr.get(), config.gopFrameCount, config.virtualIntraIntervalFrameCount)) {
            return false;
        }
        MPP_CHECK(mpp_enc_cfg_set_ptr(encoderCfg, "rc:ref_cfg", refCfgPtr.get()), false);
    }

    // 第 5 步 codec
    SET_CFG_S32("codec:type", config.codingType);
    if (config.codingType == MPP_VIDEO_CodingAVC) {
        SET_CFG_S32("h264:profile", 100);
        SET_CFG_S32("h264:cabac_en", 1);
        SET_CFG_S32("h264:cabac_idc", 0);
    }

    // 第 6 步 写回配置；每个 IDR 前带 SPS/PPS
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_CFG, encoderCfg), false);
    MppEncHeaderMode headerMode = MPP_ENC_HEADER_MODE_EACH_IDR;
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_HEADER_MODE, &headerMode), false);

    LOGI(kTag, "rc:mode=%d bps=%d gop=%d qp=%d（只有 FIXQP 用）smartGop=%d vi_len=%d", static_cast<int>(config.rcMode),
         config.targetBps, config.gopFrameCount, config.fixedQp, config.isSmartGopEnabled ? 1 : 0,
         config.virtualIntraIntervalFrameCount);
    return true;
}

bool MppEncoder::setRateControlCfg() {
    SET_CFG_S32("rc:mode", config.rcModeNumberOverride >= 0 ? config.rcModeNumberOverride : config.rcMode);

    // 输入、输出帧率一样
    SET_CFG_S32("rc:fps_in_flex", 0);
    SET_CFG_S32("rc:fps_in_num", config.fps);
    SET_CFG_S32("rc:fps_in_denom", 1);
    SET_CFG_S32("rc:fps_out_flex", 0);
    SET_CFG_S32("rc:fps_out_num", config.fps);
    SET_CFG_S32("rc:fps_out_denom", 1);

    // 码率超了也不丢帧：丢帧会让每帧 CSV 和原始 YUV 对不上，PSNR 没法算
    SET_CFG_U32("rc:drop_mode", MPP_ENC_RC_DROP_FRM_DISABLED);
    SET_CFG_U32("rc:drop_thd", 20);
    SET_CFG_U32("rc:drop_gap", 1);

    // 码率：CBR 上下限窄，VBR / AVBR 宽，FIXQP 不设上下限
    SET_CFG_S32("rc:bps_target", config.targetBps);
    switch (config.rcMode) {
    case MPP_ENC_RC_MODE_FIXQP:
        break;
    case MPP_ENC_RC_MODE_VBR:
    case MPP_ENC_RC_MODE_AVBR:
        SET_CFG_S32("rc:bps_max", config.maxBps > 0 ? config.maxBps : config.targetBps / 16 * 17);
        SET_CFG_S32("rc:bps_min", config.minBps > 0 ? config.minBps : config.targetBps / 16);
        break;
    case MPP_ENC_RC_MODE_CBR:
    default:
        SET_CFG_S32("rc:bps_max", config.maxBps > 0 ? config.maxBps : config.targetBps / 16 * 17);
        SET_CFG_S32("rc:bps_min", config.minBps > 0 ? config.minBps : config.targetBps / 16 * 15);
        break;
    }

    // QP：FIXQP 把 10 个 qp 键都设成同一个值，否则编码器会在 [min, max] 里自己调
    if (config.rcMode == MPP_ENC_RC_MODE_FIXQP && !config.shouldSetAllFixQpKeys) {
        SET_CFG_S32("rc:qp_init", config.fixedQp);
    } else if (config.rcMode == MPP_ENC_RC_MODE_FIXQP) {
        SET_CFG_S32("rc:qp_init", config.fixedQp);
        SET_CFG_S32("rc:qp_max", config.fixedQp);
        SET_CFG_S32("rc:qp_min", config.fixedQp);
        SET_CFG_S32("rc:qp_max_i", config.fixedQp);
        SET_CFG_S32("rc:qp_min_i", config.fixedQp);
        SET_CFG_S32("rc:qp_ip", 0);
        SET_CFG_S32("rc:fqp_min_i", config.fixedQp);
        SET_CFG_S32("rc:fqp_max_i", config.fixedQp);
        SET_CFG_S32("rc:fqp_min_p", config.fixedQp);
        SET_CFG_S32("rc:fqp_max_p", config.fixedQp);
    } else {
        SET_CFG_S32("rc:qp_init", -1); // -1 = 编码器按码率自己估初始 QP
        SET_CFG_S32("rc:qp_max", 51);
        SET_CFG_S32("rc:qp_min", 10);
        SET_CFG_S32("rc:qp_max_i", 51);
        SET_CFG_S32("rc:qp_min_i", 10);
        SET_CFG_S32("rc:qp_ip", 2);
        SET_CFG_S32("rc:fqp_min_i", 10);
        SET_CFG_S32("rc:fqp_max_i", 51);
        SET_CFG_S32("rc:fqp_min_p", 10);
        SET_CFG_S32("rc:fqp_max_p", 51);
    }

    SET_CFG_S32("rc:gop", config.gopFrameCount);
    return true;
}

bool MppEncoder::getHeader(std::vector<uint8_t> &header) {
    std::vector<uint8_t> headerBuffer(64 * 1024);
    MppPacket rawPacket = nullptr;
    MPP_CHECK(mpp_packet_init(&rawPacket, headerBuffer.data(), headerBuffer.size()), false);
    MppPacketPtr packetPtr(rawPacket);
    mpp_packet_set_length(packetPtr.get(), 0);
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_HDR_SYNC, packetPtr.get()), false);
    const uint8_t *headerStart = static_cast<const uint8_t *>(mpp_packet_get_pos(packetPtr.get()));
    header.assign(headerStart, headerStart + mpp_packet_get_length(packetPtr.get()));
    return true;
}

bool MppEncoder::encode(MppBuffer frameBuffer, EncodedPacket &encodedPacket, bool isInputEos) {
    encodedPacket.data.clear();
    encodedPacket.isEos = false;
    encodedPacket.isKeyFrame = false;
    encodedPacket.averageQp = -1;
    encodedPacket.isUsingLongTermRef = false;

    // 第 1 步 包成 MppFrame
    MppFrame rawFrame = nullptr;
    MPP_CHECK(mpp_frame_init(&rawFrame), false);
    MppFramePtr framePtr(rawFrame);
    mpp_frame_set_width(framePtr.get(), config.width);
    mpp_frame_set_height(framePtr.get(), config.height);
    mpp_frame_set_hor_stride(framePtr.get(), horStride);
    mpp_frame_set_ver_stride(framePtr.get(), verStride);
    mpp_frame_set_fmt(framePtr.get(), MPP_FMT_YUV420SP);
    mpp_frame_set_eos(framePtr.get(), isInputEos ? 1 : 0);
    mpp_frame_set_buffer(framePtr.get(), isInputEos ? nullptr : frameBuffer);

    // 第 2 步 送进编码器
    MPP_CHECK(encoderApi->encode_put_frame(encoderCtx, framePtr.get()), false);
    framePtr.reset();

    // 第 3 步 取包
    MppPacket rawPacket = nullptr;
    MPP_CHECK(encoderApi->encode_get_packet(encoderCtx, &rawPacket), false);
    if (!rawPacket) {
        return true;
    }
    MppPacketPtr packetPtr(rawPacket);
    encodedPacket.isEos = mpp_packet_get_eos(packetPtr.get());

    // 第 4 步 复制数据；I 帧标志和平均 QP 都在包的 meta 里
    const size_t packetLength = mpp_packet_get_length(packetPtr.get());
    if (packetLength > 0) {
        RK_S32 isIntra = 0;
        RK_S32 averageQp = -1;
        RK_S32 usedLongTermRefIndex = -1;
        if (mpp_packet_has_meta(packetPtr.get())) {
            MppMeta packetMeta = mpp_packet_get_meta(packetPtr.get());
            mpp_meta_get_s32(packetMeta, KEY_OUTPUT_INTRA, &isIntra);
            if (mpp_meta_get_s32(packetMeta, KEY_ENC_AVERAGE_QP, &averageQp) != MPP_OK) {
                averageQp = -1; // 板子上的 MPP 版本不给这一项时（计划风险 6）
            }
            // 只看“有没有这一项”，和 mpi_enc_test.c 第 831 行一样
            encodedPacket.isUsingLongTermRef =
                mpp_meta_get_s32(packetMeta, KEY_ENC_USE_LTR, &usedLongTermRefIndex) == MPP_OK;
        }
        encodedPacket.isKeyFrame = isIntra != 0;
        encodedPacket.averageQp = averageQp;
        const uint8_t *packetStart = static_cast<const uint8_t *>(mpp_packet_get_pos(packetPtr.get()));
        encodedPacket.data.assign(packetStart, packetStart + packetLength);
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
