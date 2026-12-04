// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/common/video_codec.h
// 公共类型，签名按 3_one_year_work/0_跨阶段接口.md 第 1 节
#pragma once

#include <cstdint>
#include <vector>

enum class VideoCodec { H264, H265 };

struct ParameterSets {
    std::vector<uint8_t> vps, sps, pps; // 都不带起始码；H.264 的 vps 为空
};
