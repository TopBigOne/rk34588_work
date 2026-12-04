// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/common/time_utils.h
// N8 加了 UTC 时间格式化 / 解析（WS-Security 的 Created 字段、GetSystemDateAndTime 的返回）
#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>
#include <string>

inline int64_t getSteadyTimeUs() {
    const auto sinceEpoch = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(sinceEpoch).count();
}

// 墙上时间（1970-01-01 UTC 起的秒）
inline int64_t getUnixTimeSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// 1970 起的秒 → "2026-11-29T13:45:00Z"（xs:dateTime，UTC）
inline std::string formatUtcTime(int64_t unixTimeSeconds) {
    const time_t timeValue = static_cast<time_t>(unixTimeSeconds);
    tm utcTime = {};
    gmtime_r(&timeValue, &utcTime);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utcTime);
    return text;
}

// 年月日时分秒（UTC）→ 1970 起的秒。timegm 把 tm 当成 UTC（mktime 会当成本地时间）
inline int64_t makeUnixTimeFromUtc(int year, int month, int day, int hour, int minute, int second) {
    tm utcTime = {};
    utcTime.tm_year = year - 1900;
    utcTime.tm_mon = month - 1;
    utcTime.tm_mday = day;
    utcTime.tm_hour = hour;
    utcTime.tm_min = minute;
    utcTime.tm_sec = second;
    return static_cast<int64_t>(timegm(&utcTime));
}
