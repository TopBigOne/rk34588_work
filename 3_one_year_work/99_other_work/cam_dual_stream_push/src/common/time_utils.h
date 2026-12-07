// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/common/time_utils.h
// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/common/time_utils.h
// 加了 getUnixTimeMs（给浏览器算延迟用的墙上时间）
#pragma once

#include <chrono>
#include <cstdint>
#include <thread>

inline int64_t getSteadyTimeUs() {
    const auto sinceEpoch = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(sinceEpoch).count();
}

// 墙上时间（1970-01-01 UTC 起的毫秒）：会被对时改动，只用来和浏览器的 Date.now() 对比
inline int64_t getUnixTimeMs() {
    const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(sinceEpoch).count();
}

inline void sleepForUs(int64_t durationUs) {
    if (durationUs > 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(durationUs));
    }
}
