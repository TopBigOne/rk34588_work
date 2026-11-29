#pragma once

#include <string>

// 从 startTimeText 开始按 1× 一直播（不显示，只计数），跨段、跳空档，播完或到 maxDurationSeconds 停
int runM2PlayAcrossSegments(const std::string &databaseFilePath, int channelIndex, const char *startTimeText,
                            int maxDurationSeconds);
