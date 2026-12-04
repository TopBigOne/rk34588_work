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
