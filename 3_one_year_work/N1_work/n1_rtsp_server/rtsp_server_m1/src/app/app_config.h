//
// Created by DEV on 2026/12/11.
//
#pragma once
#include <cstddef>
#include <cstdint>
// RTSP 监听端口。RTSP 的标准端口是 554（RFC 2326 第 3.2 节），但 1024 以下的端口要 root 权限才能 bind，
// 所以习惯用 8554。Mac 上靠 adb forward tcp:8554 tcp:8554 转到板子
constexpr uint16_t kRtspPort = 8554;
// RTP 头里的 PT 字段只有 7 位，所以用 uint8_t。96 是动态类型的第一个，含义由 SDP 的 a=rtpmap 说明（H264/90000）
constexpr uint8_t kPayloadType = 96;
constexpr const char *kDefaultH265FilePath = "/userdata/av/out_720p.h265";

// 摄像头：IMX415 经 ISP0 mainpath 出 NV12（节点见 Day 4 app_config.h）
constexpr const char *kCameraDevicePath = "/dev/video22";
constexpr int kCameraWidth = 1920;
constexpr int kCameraHeight = 1080;
constexpr int kCameraGopFrameCount = 60; // 2 秒一个 IDR
// 摄像头源在 URL 里的名字：rtsp://localhost:8554/camera
constexpr const char *kCameraStreamName = "camera";

// 命令行不给文件路径时用的 H.264 裸码流（Annex B）文件，板子上的路径
constexpr const char *kDefaultH264FilePath = "/userdata/av/aaa.264";
// m1 只读文件开头这么多字节去找 SPS/PPS（它们在码流最前面），不用把整个文件读进来
constexpr size_t kParameterSetSearchBytes = 1024 * 1024;
// SETUP 回复里 Session 头的 timeout（秒）：告诉客户端多久内要发一个请求保活（RFC 2326 第 12.37 节）
constexpr int kSessionTimeoutSeconds = 60;

// ---- M2 新增 ----
// 文件源按 30 fps 发（aaa.264 实际是 29.97 fps，差别不影响播放）
constexpr int kFramesPerSecond = 30;

// 视频 RTP 时间戳的时钟频率 90 kHz（RFC 6184 第 5.1 节），30 fps 时每帧 +3000
constexpr int kRtpClockRateHz = 90000;
constexpr int kRtpTimestampStepPerFrame = kRtpClockRateHz / kFramesPerSecond;

// RTP 负载上限：NAL 不超过它就单 NAL 包，超过就 FU 分片。1400 + 12（RTP 头）+ TCP/IP 头 < 以太网 MTU 1500
constexpr size_t kMaxRtpPayloadBytes = 1400;
