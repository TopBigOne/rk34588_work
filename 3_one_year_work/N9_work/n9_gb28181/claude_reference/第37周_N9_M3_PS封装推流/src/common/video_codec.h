// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/common/video_codec.h
#pragma once

#include <cstdint>
#include <vector>

enum class VideoCodec { H264, H265 };

struct ParameterSets {
    std::vector<uint8_t> vps, sps, pps; // 都不带起始码；H.264 的 vps 为空
};
