// 来源：3_one_year_work/N10_work/n10_ai_event/claude_reference/第18周_N10_M3_YOLOv8和NPU多核/src/common/video_codec.h
// 按 3_one_year_work/0_跨阶段接口.md 第 1 节
#pragma once

#include <cstdint>
#include <vector>

enum class VideoCodec { H264, H265 };

struct ParameterSets {
    std::vector<uint8_t> vps, sps, pps; // 都不带起始码；H.264 的 vps 为空
};
