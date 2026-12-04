// 从 H.264 SPS 里解出画面宽高（FFmpeg 推 RTMP 时 AVCodecParameters 必须填宽高，否则 avformat_write_header 返回 EINVAL）。
// 只解到 frame_cropping 为止，不解 VUI。Mac 上能单测
#pragma once

#include <cstdint>
#include <vector>

// sps 不带起始码，sps[0] 是 NAL 头（0x67）。成功返回 true
bool parseH264SpsResolution(const std::vector<uint8_t> &sps, int &outputWidth, int &outputHeight);
