#pragma once

#include <cstdint>

#include "media/video_codec.h"

// NAL 头的位布局（RTP 打包要照抄 / 改写它，所以要知道每一位是什么）：
//
//   H.264，1 字节（H.264 标准 7.3.1 节，RFC 6184 第 1.3 节）：
//     +---------------+
//     |0|1|2|3|4|5|6|7|
//     +-+-+-+-+-+-+-+-+
//     |F|NRI|  Type   |    F：forbidden_zero_bit，必须 0；NRI：重要程度 0～3（0 = 丢了不影响别的帧）；Type：NAL 类型
//     +---------------+    例：0x67 = 0|11|00111 → SPS；0x65 = 0|11|00101 → IDR；0x41 = 0|10|00001 → 普通 slice
//
//   H.265，2 字节（RFC 7798 第 1.1.4 节）：
//     F(1) | Type(6) | LayerId(6) | TID(3)，例：40 01 → Type 32（VPS）
//
// FU-A 分片时：FU indicator 照抄 F 和 NRI，类型换成 28；原来的 Type 放进 FU header 的低 5 位

/**
 * @brief 取 NAL 类型
 * @param[in] codec     编码格式
 * @param[in] nalHeader NAL 的第一个字节（H.265 的 NAL 头有 2 字节，类型在第一个字节里）
 * @return H.264：nal[0] & 0x1F（1 普通 slice、5 IDR、6 SEI、7 SPS、8 PPS）；
 *         H.265：(nal[0] >> 1) & 0x3F（19/20 IDR、32 VPS、33 SPS、34 PPS、39 SEI）
 */
int getNalType(VideoCodec codec, const uint8_t *nalHeader);

/**
 * @brief 是不是 VCL NAL（Video Coding Layer，装着画面数据的 slice）；不是的就是参数集、SEI 这类辅助信息
 * @param[in] codec   编码格式
 * @param[in] nalType getNalType 的返回值
 * @return H.264：类型 1～5；H.265：类型 0～31
 * @note 分帧时靠它判断“一帧到这里结束”
 */
bool isVclNal(VideoCodec codec, int nalType);

/**
 * @brief 是不是关键帧（解码器从这里开始能独立解码）
 * @param[in] codec   编码格式
 * @param[in] nalType getNalType 的返回值
 * @return H.264：类型 5（IDR）；H.265：类型 16～21（IRAP：BLA、IDR、CRA）
 */
bool isKeyFrameNal(VideoCodec codec, int nalType);
