#pragma once

#include <string>

// 列出一个通道的段和空档（挑测试时间点用）
int runListRecordings(const std::string &databaseFilePath, int channelIndex);
// timeText："2027-08-16 14:05:30"、Unix 毫秒，或 "random"（随机 kM1RandomPointCount 个点）
int runM1SeekToTime(const std::string &databaseFilePath, int channelIndex, const char *timeText);
int runM1Selftest();
