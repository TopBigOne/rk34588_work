#pragma once

#include <string>
#include <vector>

// 开工第 A 步：每个 URL 一个线程，用 FfmpegFrameSource 同时拉，每 5 秒打印每路的帧数、帧率、码率、关键帧数；
// 断线（Timeout / Error / StreamEnded）后隔 reconnectIntervalMs 重连，打印“断线多久才发现”和“重连花了多久”。
// 只依赖 FFmpeg，Mac 上也能跑。返回 0 = 跑完 durationSeconds，1 = 参数不对
int runProbeRtspChannels(const std::vector<std::string> &urls, int durationSeconds, int reconnectIntervalMs);
