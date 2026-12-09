#pragma once

#include <cstddef>
#include <cstdint>

// 板子上监听的端口。live555 占 554，N1 用 8554，M4 抓包对照时两个服务能同时跑
constexpr uint16_t kRtspPort = 8554;

// SDP 和 RTP 头里的 payload type：96～127 是动态类型，具体编码由 SDP 的 a=rtpmap 说明
constexpr uint8_t kPayloadType = 96;

// 默认输入文件（板子上）
constexpr const char *kDefaultH264FilePath = "/userdata/av/aaa.264";
constexpr const char *kDefaultH265FilePath = "/userdata/av/out_720p.h265";

// 摄像头：IMX415 经 ISP0 mainpath 出 NV12（节点见 Day 4 app_config.h）
constexpr const char *kCameraDevicePath = "/dev/video22";
constexpr int kCameraWidth = 1920;
constexpr int kCameraHeight = 1080;
constexpr int kCameraGopFrameCount = 60; // 2 秒一个 IDR
// 摄像头源在 URL 里的名字：rtsp://localhost:8554/camera
constexpr const char *kCameraStreamName = "camera";

// M1 只从文件开头找 SPS/PPS，读 1 MB 足够（aaa.264 第一个 IDR 前就有 SPS/PPS）
constexpr size_t kParameterSetSearchBytes = 1024 * 1024;

// 回复里 Session 头带的超时（秒）。FFmpeg 默认也是 60
constexpr int kSessionTimeoutSeconds = 60;

// 文件源按 30 fps 发（aaa.264 实际是 29.97 fps，差别不影响播放）
constexpr int kFramesPerSecond = 30;

// 视频 RTP 时间戳的时钟频率 90 kHz（RFC 6184 第 5.1 节），30 fps 时每帧 +3000
constexpr int kRtpClockRateHz = 90000;
constexpr int kRtpTimestampStepPerFrame = kRtpClockRateHz / kFramesPerSecond;

// RTP 负载上限：NAL 不超过它就单 NAL 包，超过就 FU 分片。1400 + 12（RTP 头）+ TCP/IP 头 < 以太网 MTU 1500
constexpr size_t kMaxRtpPayloadBytes = 1400;
