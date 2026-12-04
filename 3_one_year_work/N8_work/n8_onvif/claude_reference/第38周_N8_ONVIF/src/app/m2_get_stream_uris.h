#pragma once

#include <cstdint>
#include <string>

struct M2Options {
    std::string userName;
    std::string password;
    std::string probeTargetAddress; // 空串 = 组播
    int probeWaitMs = 0;
    int64_t clockSkewSeconds = 0;   // 故障注入：Created 故意偏这么多秒
    bool shouldProbeStream = true;  // 拿到地址后用 libavformat 拉一下
};

// M2：发现 → 时钟偏差 → Media 服务地址 → Profiles → 每个 Profile 的 RTSP 地址 → 写通道配置 → 拉流检查第一个
int runM2GetStreamUris(const M2Options &options);
