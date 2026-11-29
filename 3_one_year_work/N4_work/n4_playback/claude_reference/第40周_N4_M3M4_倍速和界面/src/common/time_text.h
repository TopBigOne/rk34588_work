#pragma once

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

// 不用 strtoll / sscanf：工具链的 glibc 头文件是 2.38，C++20 下它们会变成 __isoc23_strtoll / __isoc23_sscanf，
// 板子的 glibc 没有这两个符号，程序启动就报 “GLIBC_2.38 not found”（2026-11-29 上板实测）。
// std::from_chars 是 libstdc++ 自己实现的，不依赖 glibc 版本

// 从 text 读一个整数，读完后 text 指向后面的字符；读不到返回 false
inline bool readIntegerAndAdvance(const char *&text, const char *textEnd, long long &outputValue) {
    const std::from_chars_result result = std::from_chars(text, textEnd, outputValue);
    if (result.ec != std::errc() || result.ptr == text) {
        return false;
    }
    text = result.ptr;
    return true;
}

// "2027-08-16 14:05:30"（可带 ".123" 毫秒，本地时间）或纯数字（Unix 毫秒）→ Unix 毫秒；解析失败返回 -1
inline int64_t parseLocalTimeTextToMs(const char *timeText) {
    const std::string text(timeText);
    const char *cursor = text.data();
    const char *textEnd = text.data() + text.size();
    long long fields[7] = {0, 0, 0, 0, 0, 0, 0}; // 年 月 日 时 分 秒 毫秒
    if (!readIntegerAndAdvance(cursor, textEnd, fields[0])) {
        return -1;
    }
    if (cursor == textEnd) {
        return fields[0]; // 纯数字：Unix 毫秒
    }
    const char kSeparators[] = {'-', '-', ' ', ':', ':', '.'}; // 每个字段前面的分隔符
    int fieldCount = 1;
    for (; fieldCount < 7 && cursor < textEnd; fieldCount++) {
        if (*cursor != kSeparators[fieldCount - 1]) {
            return -1;
        }
        cursor++;
        if (!readIntegerAndAdvance(cursor, textEnd, fields[fieldCount])) {
            return -1;
        }
    }
    if (fieldCount < 6 || cursor != textEnd) {
        return -1;
    }
    tm localTime = {};
    localTime.tm_year = static_cast<int>(fields[0]) - 1900; // tm_year 从 1900 年算
    localTime.tm_mon = static_cast<int>(fields[1]) - 1;     // tm_mon 从 0 算
    localTime.tm_mday = static_cast<int>(fields[2]);
    localTime.tm_hour = static_cast<int>(fields[3]);
    localTime.tm_min = static_cast<int>(fields[4]);
    localTime.tm_sec = static_cast<int>(fields[5]);
    localTime.tm_isdst = -1; // 让 mktime 自己判断夏令时
    const time_t unixSeconds = std::mktime(&localTime); // 按本地时区（板子要先 . /etc/profile 拿到 TZ）
    if (unixSeconds == static_cast<time_t>(-1)) {
        return -1;
    }
    return static_cast<int64_t>(unixSeconds) * 1000 + fields[6];
}

// Unix 毫秒 → "2027-08-16 14:05:30.123"（本地时间）
inline std::string formatMsAsLocalTimeText(int64_t unixMs) {
    const time_t unixSeconds = static_cast<time_t>(unixMs / 1000);
    tm localTime = {};
    localtime_r(&unixSeconds, &localTime);
    char text[32];
    std::snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d:%02d.%03d", localTime.tm_year + 1900,
                  localTime.tm_mon + 1, localTime.tm_mday, localTime.tm_hour, localTime.tm_min, localTime.tm_sec,
                  static_cast<int>(unixMs % 1000));
    return text;
}
