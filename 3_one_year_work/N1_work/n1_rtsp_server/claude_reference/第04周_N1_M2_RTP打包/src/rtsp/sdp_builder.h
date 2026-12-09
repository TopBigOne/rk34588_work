#pragma once

#include <cstdint>
#include <string>

#include "media/parameter_sets.h"
#include "media/video_codec.h"

/**
 * @brief 生成 DESCRIBE 回复里的 SDP（一路视频，RTP over TCP）
 * @param[in] codec         编码格式
 * @param[in] parameterSets 参数集（H.264：SPS、PPS）
 * @param[in] payloadType   RTP payload type（96）
 * @return SDP 文本，每行 \r\n 结尾；M1、M2 只支持 H.264，传 H.265 返回空串（M3 加）
 * @note 媒体级 a=control:track0，客户端 SETUP 的 URL = Content-Base + "track0"
 */
std::string buildSdp(VideoCodec codec, const ParameterSets &parameterSets, uint8_t payloadType);
