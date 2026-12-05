//
// Created by DEV on 2026/11/26.
//

#pragma once

#include "common/mpp_utils.h"
#include <rockchip/rk_mpi.h>
#include <string>
#include <vector>

/** 编码参数 */
struct EncoderConfig {
    int width                = 1920; // 画面宽，单位像素
    int height               = 1080; // 画面高，单位像素
    int horStride            = 0; // 输入 buffer 一行占多少字节；0 = 按 ALIGN(width, 16) 算
    int verStride            = 0; // 输入 buffer 的 Y 平面占多少行；0 = 按 ALIGN(height, 16) 算
    MppCodingType codingType = MPP_VIDEO_CodingAVC; // MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
    MppEncRcMode rcMode      = MPP_ENC_RC_MODE_CBR; // 码率控制：CBR = 固定码率
    int bps                  = 4 * 1000 * 1000; // 目标码率，单位 bit/s
    int fps                  = 30; // 帧率
    int gop                  = 60; // 每隔多少帧一个 I 帧
};

struct EncodedPacket {
    std::vector<uint8_t> data;
    bool isKeyFrame = false;
    bool isEos      = false;
};

class MppEncoder {

public:
    MppEncoder() = default;

    MppEncoder(const MppEncoder&)            = delete;
    MppEncoder& operator=(const MppEncoder&) = delete;
    ~MppEncoder();

    bool init(const EncoderConfig& config);

    bool getHeader(std::vector<uint8_t>& header);

    bool encode(MppBuffer frameBuffer, EncodedPacket& packet, bool isInputEos);

private:
    std::string logName;
    MppCtx encoderCtx    = nullptr;
    MppApi* encoderApi   = nullptr;
    MppEncCfg encoderCfg = nullptr;
    EncoderConfig config;
    int horStride = 0;
    int verStride = 0;
};
