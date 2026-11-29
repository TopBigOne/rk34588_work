#pragma once

#include <string>

#include "gb28181/gb_device_config.h"

// 平台参数：WVP docker 版 README 写的 SIP 端口 8116（已核对 README）；ID、域、密码是 WVP 常见默认值（推断），
// M1 在网页"国标设置"里核对后改这里，记到 platform/平台参数.md
inline constexpr const char *kPlatformId = "34020000002000000001";
inline constexpr const char *kPlatformDomain = "3402000000";
inline constexpr int kPlatformSipPort = 8116;
inline constexpr const char *kSipPassword = "12345678";

// 设备：前 8 位中心编码 + 2 位行业 + 3 位类型（132 = 网络摄像机，131 = 摄像机通道，推断）+ 1 位网络 + 6 位序号
inline constexpr const char *kDeviceId = "34020000001320000001";
inline constexpr const char *kChannelId = "34020000001310000001";
inline constexpr const char *kDeviceName = "RK3588-IPC";
inline constexpr const char *kChannelName = "RK3588-Camera";

inline constexpr int kLocalSipPort = 5060;
inline constexpr int kRegisterExpiresSeconds = 3600;
inline constexpr int kKeepaliveIntervalSeconds = 60;
inline constexpr int kMaxKeepaliveMissCount = 3;
inline constexpr int kSipReceiveTimeoutMs = 200; // 主循环一轮最多等多久；心跳 60 秒一次，200 ms 精度够

// 第 37 周：码流源和输出。摄像头已拆（2026-11），M3c 也用文件源按 30 fps 循环推，当成实时流
inline constexpr const char *kDefaultInputPath = "/userdata/av/aaa.264";
inline constexpr const char *kDefaultPsOutputPath = "/userdata/av/n9_out.ps";
inline constexpr int kSourceFps = 30; // aaa.264 是 29.97 fps，按 30 打时间戳（N3 同样的做法）
inline constexpr int kLocalRtpPort = 30000;

inline GbDeviceConfig makeDefaultDeviceConfig(const std::string &platformIp, int platformPort,
                                              const std::string &password) {
    GbDeviceConfig config;
    config.deviceId = kDeviceId;
    config.deviceName = kDeviceName;
    config.channelId = kChannelId;
    config.channelName = kChannelName;
    config.platformId = kPlatformId;
    config.platformDomain = kPlatformDomain;
    config.platformIp = platformIp;
    config.platformPort = platformPort;
    config.password = password;
    config.localSipPort = kLocalSipPort;
    config.registerExpiresSeconds = kRegisterExpiresSeconds;
    config.keepaliveIntervalSeconds = kKeepaliveIntervalSeconds;
    config.maxKeepaliveMissCount = kMaxKeepaliveMissCount;
    config.localRtpPort = kLocalRtpPort;
    config.pushFps = kSourceFps;
    return config;
}
