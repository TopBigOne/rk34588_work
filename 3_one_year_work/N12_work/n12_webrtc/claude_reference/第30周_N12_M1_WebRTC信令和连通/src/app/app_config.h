#pragma once

#include <cstdint>
#include <cstdlib>

#include <rtc/rtc.hpp>

inline constexpr uint16_t kSignalingPort = 8000;        // WebSocket 信令；Mac 上 adb forward tcp:8000 tcp:8000
inline constexpr int kIceGatheringTimeoutMs = 5000;
inline constexpr int kAnswerTimeoutMs = 120 * 1000;     // 手动复制粘贴要留足时间
inline constexpr int kConnectTimeoutMs = 15 * 1000;     // 设置 answer 之后，ICE + DTLS 完成要多久（局域网一般 1 秒内，推断）

// 板子和 Mac 在同一个局域网，靠 host candidate 直连，不配 STUN/TURN。
// disableAutoNegotiation：加 track / DataChannel 时不自动生成 offer，由我们在全部加完以后手动 setLocalDescription
inline rtc::Configuration makeLanRtcConfig() {
    rtc::Configuration config;
    config.disableAutoNegotiation = true;
    // 只在板上回环自测时用：N12_ICE_BIND_ADDRESS=127.0.0.1（libjuice 默认不收集回环地址）
    if (const char *bindAddress = std::getenv("N12_ICE_BIND_ADDRESS")) {
        config.bindAddress = bindAddress;
    }
    return config;
}
