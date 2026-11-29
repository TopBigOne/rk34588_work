#pragma once

#include <string>

// M2：8080 端口出 HTTP-FLV（/live.flv）和网页。maxDurationSeconds = 0 时一直跑到 Ctrl+C
int runM2HttpFlvLive(const std::string &inputFilePath, const std::string &webRootDir, int maxDurationSeconds);
