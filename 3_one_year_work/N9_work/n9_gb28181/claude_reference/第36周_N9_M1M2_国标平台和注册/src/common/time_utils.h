// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/common/time_utils.h
#pragma once

#include <chrono>
#include <cstdint>
#include <thread>

inline int64_t getSteadyTimeUs() {
    const auto sinceEpoch = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(sinceEpoch).count();
}

inline int64_t getUnixTimeMs() {
    const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(sinceEpoch).count();
}

inline void sleepForUs(int64_t durationUs) {
    if (durationUs > 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(durationUs));
    }
}
