#pragma once

#include <cstddef>

// 码流来源：prepare_test_stream_on_board.sh 用板子的 ffmpeg（libx264）把 aaa.264 转成 GOP 30、无 B 帧
// （HLS 只能在 IDR 处切分片，1 秒分片要求 GOP ≤ 30 帧；没有 B 帧 → PTS = DTS，FLV 的 CTS、TS 的 DTS 都不用写）
inline constexpr const char *kDefaultInputFilePath = "/userdata/av/n7_gop30_1080p.h264";
inline constexpr int kSourceFps = 30;

// M1
inline constexpr const char *kDefaultM1OutputFilePath = "/userdata/av/n7_m1.flv";
inline constexpr int kDefaultM1FrameCount = 300; // 10 秒

// M2 起
inline constexpr int kHttpPort = 8080;
inline constexpr const char *kDefaultWebRootDir = "/tmp/CLion/run/n7_web"; // run_on_board_with_mac.sh 把 web/ 推到这里
inline constexpr size_t kSessionQueueCapacity = 90; // 每个客户端最多攒 3 秒的帧，再多就丢到下一个关键帧
inline constexpr int kStatsLogIntervalSeconds = 5;

// M3 起：HLS
inline constexpr const char *kDefaultHlsOutputDir = "/tmp/n7_hls"; // tmpfs：不磨 eMMC，重启清空无所谓
inline constexpr int kDefaultHlsSegmentDurationMs = 2000;           // 第 34 周任务 6 要试 1000 / 2000 / 6000
inline constexpr int kHlsWindowSegmentCount = 5;                    // m3u8 里保留几个分片
