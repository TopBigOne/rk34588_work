#pragma once

#include <string>

// M3：同一路码流同时出 HTTP-FLV（/live.flv）和 HLS（/hls/live.m3u8）。M4 的手机端也连它
int runM3HttpFlvAndHls(const std::string &inputFilePath, const std::string &webRootDir, int maxDurationSeconds,
                       int segmentDurationMs, const std::string &hlsOutputDir);
