//
// Created by DEV on 2026/12/11.
//
#pragma once
#include <cstddef>
#include <cstdint>
constexpr uint16_t kRtspPort = 8554;
// RTP 头里的 PT 字段只有 7 位，所以用 uint8_t。96 是动态类型的第一个，含义由 SDP 的 a=rtpmap 说明（H264/90000）
constexpr uint8_t kPayloadType = 96;

constexpr const char *kDefaultH264FilePath = "/userdata/av/aaa.264";
constexpr size_t kParameterSetSearchBytes = 1024 * 1024;
constexpr int kSessionTimeoutSeconds = 60;

// ---- M2 新增 ----
// 文件源按 30 fps 发（aaa.264 实际是 29.97 fps，差别不影响播放）
constexpr int kFramesPerSecond = 30;

// 视频 RTP 时间戳的时钟频率 90 kHz（RFC 6184 第 5.1 节），30 fps 时每帧 +3000
constexpr int kRtpClockRateHz = 90000;
constexpr int kRtpTimestampStepPerFrame = kRtpClockRateHz / kFramesPerSecond;

// RTP 负载上限：NAL 不超过它就单 NAL 包，超过就 FU 分片。1400 + 12（RTP 头）+ TCP/IP 头 < 以太网 MTU 1500
constexpr size_t kMaxRtpPayloadBytes = 1400;
