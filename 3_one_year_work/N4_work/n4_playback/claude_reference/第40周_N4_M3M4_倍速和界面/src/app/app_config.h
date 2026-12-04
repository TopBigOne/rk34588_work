#pragma once

#include <cstdint>

// 测试录像：prepare_test_recordings.sh 用 N3 程序在这里造。用 N5 等其他阶段的录像时，命令行最后给数据库路径
inline constexpr const char *kRecordRootDir = "/userdata/n4_test_rec";
inline constexpr const char *kRecordIndexFileName = "record_index.db";
inline constexpr const char *kOutputDir = "/userdata/n4_out";
inline constexpr int kDefaultChannelIndex = 0;

// M1：随机挑几个时间点
inline constexpr int kM1RandomPointCount = 10;

// M2：最多播多久（按 1× 实时算，3 段 × 60 秒不到 4 分钟）
inline constexpr int kM2MaxDurationSeconds = 600;

// M3：倍速。默认跑 60 秒录像；回调里用 RGA 转成竖屏宽度的 16:9 画面（和界面一样的开销）
inline constexpr int kM3RecordingSeconds = 60;
inline constexpr int kMaxPresentFps = 30;
inline constexpr double kKeyFrameOnlyRateThreshold = 8.0;
inline constexpr int kScreenWidth = 1080;  // 板子屏幕 DSI 竖屏 1080×1920
inline constexpr int kScreenHeight = 1920;
inline constexpr int kM3RgaOutputWidth = 1072;  // RGA 输出 RGBX 宽要 16 对齐（rga_color_converter.h）
inline constexpr int kM3RgaOutputHeight = 604;  // ≈ 1072 × 9 / 16，取偶数
