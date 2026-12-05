//
// Created by DEV on 2026/11/27.
//

#include "mpp_decoder.h"

#include "common/log.h"
#include <utility>
static const char* const kTag = "MppDecoder";


bool MppDecoder::init(MppCodingType codingType, const char* requestLogName) {
    if (decoderCtx) {
        LOGE(kTag, "init 只能调用一次");
        return false;
    }
    logName = requestLogName;
    // step 1:
    MPP_CHECK(mpp_create(&decoderCtx, &decoderApi), false);
    // step 2:
    MPP_CHECK(mpp_init(decoderCtx, MPP_CTX_DEC, codingType), false);

    // step 3:
    MPP_CHECK(mpp_dec_cfg_init(&decoderCfg), false);
    // step 3-1:
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_GET_CFG, decoderCfg), false);
    MPP_CHECK(mpp_dec_cfg_set_u32(decoderCfg, "base:split_parse", 1), false);
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_CFG, decoderCfg), false);
    return true;
}
FeedResult MppDecoder::feed(const uint8_t* data, size_t sizeBytes, bool isEos) {
    // step 1:
    MppPacket rawPacket = nullptr;
    MPP_CHECK(mpp_packet_init(&rawPacket, const_cast<uint8_t*>(data), sizeBytes), FeedResult::Error);
    MppPacketPtr packetPtr(rawPacket);
    if (isEos) {
        mpp_packet_set_eos(packetPtr.get());
    }
    // step 2:
    auto decodePutPacketResult = decoderApi->decode_put_packet(decoderCtx, packetPtr.get());
    if (decodePutPacketResult == MPP_OK) {
        return FeedResult::Sent;
    }

    if (decodePutPacketResult == MPP_ERR_BUFFER_FULL) {
        return FeedResult::Full;
    }
    LOGE(kTag, "[%s] decode_put_packet ret=%d", logName.c_str(), static_cast<int>(decodePutPacketResult));
    return FeedResult::Error;
}


GetFrameResult MppDecoder::getFrame(MppFramePtr& outputFramePtr) {
    while (true) {
        MppFrame rawFrame = nullptr;
        MPP_CHECK(decoderApi->decode_get_frame(decoderCtx, &rawFrame), GetFrameResult::Error);
        if (!rawFrame) {
            return GetFrameResult::None;
        }
        MppFramePtr rawFramePtr(rawFrame);
        if (mpp_frame_get_info_change(rawFrame)) {
            // info change 帧，没有画面，只告诉了宽高，stride 定下来了，请准备内存池
            if (!handleInfoChange(rawFrame)) {
                return GetFrameResult::Error;
            }
            continue;
        }
        outputFramePtr = std::move(rawFramePtr);
        return GetFrameResult::Frame;
    }
}

/**
 * 处理info change
 * @param infoChangeFrame
 * @return
 * @note：
 * step 1: 读参数
 * step 2: 准备内存池
 * step 3: 交给解码器，并告诉它 “准备好了”
 */
bool MppDecoder::handleInfoChange(MppFrame infoChangeFrame) {
    // step 1:
    RK_U32 width        = mpp_frame_get_width(infoChangeFrame);
    RK_U32 height       = mpp_frame_get_height(infoChangeFrame);
    RK_U32 horStride    = mpp_frame_get_hor_stride(infoChangeFrame);
    RK_U32 verStride    = mpp_frame_get_ver_stride(infoChangeFrame);
    size_t frameBufSize = mpp_frame_get_buf_size(infoChangeFrame);
    infoChangeCount++;
    LOGI(kTag, "[%s] info change：%ux%u，stride %ux%u，buf_size %zu", logName.c_str(), width, height, horStride,
        verStride, frameBufSize);
    // step 2:
    if (bufferGroupPtr) {
        MPP_CHECK(mpp_buffer_group_clear(bufferGroupPtr.get()), false);
    } else {
        MppBufferGroup rawBufferGroup = nullptr;
        MPP_CHECK(mpp_buffer_group_get_internal(&rawBufferGroup, MPP_BUFFER_TYPE_DRM), false);
        bufferGroupPtr.reset(rawBufferGroup);
    }
    MPP_CHECK(mpp_buffer_group_limit_config(bufferGroupPtr.get(), frameBufSize, kFrameBufferCount), false);
    // step 3:
    // MPP_DEC_SET_EXT_BUF_GROUP: set external buffer group to mpp decoder
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_EXT_BUF_GROUP, bufferGroupPtr.get()), false);
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_INFO_CHANGE_READY, nullptr), false);
    return true;
}

MppDecoder::~MppDecoder() {
    if (decoderCfg) {
        mpp_dec_cfg_deinit(decoderCfg);
    }
    if (decoderCtx) {
        mpp_destroy(decoderCtx);
    }
}
