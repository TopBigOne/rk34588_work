#pragma once

#include <cstdint>

#include "media/video_codec.h"

/**
 * @brief 取 NAL 类型
 * @param[in] codec     编码格式
 * @param[in] nalHeader NAL 的第一个字节（H.265 的 NAL 头有 2 字节，类型在第一个字节里）
 * @return H.264：nal[0] & 0x1F（1 普通 slice、5 IDR、6 SEI、7 SPS、8 PPS）；
 *         H.265：(nal[0] >> 1) & 0x3F（19/20 IDR、32 VPS、33 SPS、34 PPS、39 SEI）
 */
int getNalType(VideoCodec codec, const uint8_t *nalHeader);

/**
 * @brief 是不是 VCL NAL（装着画面数据的 slice）
 * @return H.264：类型 1～5；H.265：类型 0～31
 */
bool isVclNal(VideoCodec codec, int nalType);

/**
 * @brief 是不是关键帧（解码器从这里开始能独立解码）
 * @return H.264：类型 5（IDR）；H.265：类型 16～21（IRAP：BLA、IDR、CRA）
 */
bool isKeyFrameNal(VideoCodec codec, int nalType);
