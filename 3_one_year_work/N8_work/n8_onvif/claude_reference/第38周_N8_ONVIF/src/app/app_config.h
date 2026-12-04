#pragma once

#include <cstdint>

// 账号要用 IPC 网页里建的 ONVIF 用户（很多 IPC 的 ONVIF 用户和网页登录用户是分开的，推断）。
// 下面是 tools/fake_onvif_device 的默认账号；真 IPC 用 --user / --password 传
inline constexpr const char *kDefaultOnvifUserName = "admin";
inline constexpr const char *kDefaultOnvifPassword = "n8pass";
inline constexpr int kDefaultProbeWaitMs = 3000;   // 等 ProbeMatch 多久：设备按规范会随机延迟 0～500 ms 再回（推断）
inline constexpr int kStreamProbePacketCount = 60; // 拉流检查读几个包（30 fps 约 2 秒）
#ifdef __APPLE__
inline constexpr const char *kChannelsFilePath = "/tmp/n8_discovered_channels.conf";
#else
inline constexpr const char *kChannelsFilePath = "/userdata/av/n8_discovered_channels.conf";
#endif
