//
// Created by DEV on 2026/12/15.
//
// SDP 的生成。SDP（Session Description Protocol，RFC 4566）是一段纯文本，描述“这路流里有什么”：
// 几路媒体、什么编码、RTP payload type 是几号、时钟频率多少、解码器初始化要的参数。
// 客户端发 DESCRIBE，服务端把 SDP 放在回复正文里；客户端读完 SDP 才知道要 SETUP 哪几路、怎么解码。
//
#pragma once

#include <cstdint>
#include <string>
#include "media/parameter_sets.h"
#include "media/video_codec.h"

/**
 * @brief 生成只含一路视频的 SDP 文本，DESCRIBE 回复的正文
 * @param[in] codec         视频编码：H264 或 H265（M3 加）
 * @param[in] parameterSets 从码流开头找到的参数集（不带起始码）。H.264：SPS、PPS，填 profile-level-id 和 sprop-parameter-sets；
 *                          H.265：VPS、SPS、PPS，填 sprop-vps / sprop-sps / sprop-pps
 * @param[in] payloadType   RTP payload type，动态类型范围 96～127，本工程用 96；
 *                          必须和 RTP 头里的 PT 一样，客户端靠它把 RTP 包和 SDP 里的 m= 行对上
 * @return SDP 文本，每行以 \r\n 结尾；SPS 不到 4 字节、没有 PPS、H.265 没有 VPS 时返回空字符串
 * @note 输出示例（aaa.264）：
 *       v=0
 *       o=- 0 0 IN IP4 127.0.0.1
 *       s=n1_rtsp_server
 *       c=IN IP4 0.0.0.0
 *       t=0 0
 *       a=control:*
 *       m=video 0 RTP/AVP 96
 *       a=rtpmap:96 H264/90000
 *       a=fmtp:96 packetization-mode=1;profile-level-id=42C028;sprop-parameter-sets=Z0LAKNlA...,aMkjLIA=
 *       a=control:track0
 *       H.265 时 a=rtpmap / a=fmtp 两行换成：
 *       a=rtpmap:96 H265/90000
 *       a=fmtp:96 sprop-vps=QAEMAf...;sprop-sps=QgEBAW...;sprop-pps=RAHA...
 */
std::string buildSdp(VideoCodec codec, const ParameterSets &parameterSets, uint8_t payloadType);
