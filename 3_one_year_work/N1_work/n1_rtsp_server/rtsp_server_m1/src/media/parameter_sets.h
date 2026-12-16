#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "media/video_codec.h"

// 参数集：解码器开始解码前必须先拿到的“说明书”（宽高、profile、熵编码方式等）。都不带起始码；H.264 时 vps 为空。
// 放进 SDP 的 sprop-parameter-sets，客户端 DESCRIBE 完就能初始化解码器，不用等码流里的下一个 SPS/PPS
struct ParameterSets {
    std::vector<uint8_t> vps; // 视频参数集（Video Parameter Set），只有 H.265 有
    std::vector<uint8_t> sps; // 序列参数集（Sequence Parameter Set）：profile、level、宽高等整段视频的参数
    std::vector<uint8_t> pps; // 图像参数集（Picture Parameter Set）：熵编码方式等多帧共用的参数
};

// DESCRIBE 要的全部信息：URL 里的流名字、编码格式、参数集
struct StreamDescription {
    std::string streamName;              // URL 里的路径，例如 rtsp://host:8554/aaa.264 里的 "aaa.264"
    VideoCodec codec = VideoCodec::H264; // 编码格式
    ParameterSets parameterSets;         // 从码流开头找到的参数集
};

/**
 * @brief 在码流里找第一个 SPS、PPS（H.265 还有 VPS）
 * @param[in]  codec           编码格式，决定 NAL 头怎么解析
 * @param[in]  streamData      Annex B 码流
 * @param[in]  streamSizeBytes 字节数
 * @param[out] outputSets      找到的参数集（拷贝出来，不依赖 streamData）
 * @return true = 该有的都找到了（H.264：SPS + PPS；H.265：VPS + SPS + PPS）
 * @note NAL 类型：H.264 是 nal[0] & 0x1F（SPS 7、PPS 8）；H.265 是 (nal[0] >> 1) & 0x3F（VPS 32、SPS 33、PPS 34）
 */
bool findParameterSets(VideoCodec codec, const uint8_t *streamData, size_t streamSizeBytes,
                       ParameterSets &outputSets);
