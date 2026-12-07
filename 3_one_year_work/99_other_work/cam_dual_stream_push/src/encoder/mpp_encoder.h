// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/encoder/mpp_encoder.h
// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/encoder/mpp_encoder.h（再往前是 Day 4）
// 来源：1_base_work/day4_rga/src/encoder/mpp_encoder.h
// 改动：EncoderConfigArg → EncoderConfig；加 h264Profile（WebRTC 实验要切 Baseline）；加 requestIdrFrame()（PLI → IDR）
#pragma once

#include <cstdint>
#include <rockchip/rk_mpi.h>
#include <vector>

struct EncoderConfig {
    int width = 1920;
    int height = 1080;
    int horStride = 0; // 0 = 按 16 对齐自己算；摄像头输入时要填驱动给的
    int verStride = 0;
    MppEncRcMode rcMode = MPP_ENC_RC_MODE_CBR;
    int bps = 4 * 1000 * 1000;
    int fps = 30;
    int gop = 60;
    int h264Profile = 100; // 100 = High，77 = Main，66 = Baseline（关 CABAC，等于 Constrained Baseline 的用法）
    int rotation = 0;      // 0 / 1 = 90° / 2 = 180° / 3 = 270°
};

struct EncodedPacket {
    std::vector<uint8_t> data; // Annex-B；IDR 前面带 SPS/PPS（MPP_ENC_HEADER_MODE_EACH_IDR）
    bool isKeyFrame = false;
};

class MppEncoder {
public:
    MppEncoder() = default;
    ~MppEncoder();
    MppEncoder(const MppEncoder &) = delete;
    MppEncoder &operator=(const MppEncoder &) = delete;

    bool init(const EncoderConfig &requestedConfig);
    bool getHeader(std::vector<uint8_t> &header); // SPS + PPS，Annex-B
    bool encode(MppBuffer frameBuffer, EncodedPacket &encodedPacket);
    // 下一帧编成 IDR（MPP_ENC_SET_IDR_FRAME）。和 encode 在同一个线程调
    bool requestIdrFrame();

private:
    MppCtx encoderCtx = nullptr;
    MppApi *encoderApi = nullptr;
    MppEncCfg encoderCfg = nullptr;
    EncoderConfig config;
    int horStride = 0;
    int verStride = 0;
};
