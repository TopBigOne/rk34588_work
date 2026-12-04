#pragma once

#include <cstdint>

#include "webrtc/rtc_defaults.h" // ICE 配置和超时（第 31 周从这里挪过去）

inline constexpr uint16_t kSignalingPort = 8000; // WebSocket 信令；Mac 上 adb forward tcp:8000 tcp:8000
inline constexpr const char *kDefaultTestStreamPath = "/userdata/av/aaa.264"; // m2 file 不写路径时的默认输入（板子上已有，1080p 29.97 fps）
