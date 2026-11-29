#pragma once

#include <cstdint>
#include <memory>

#include "source/access_unit_source.h"

// 一帧码流 + 时间。一帧同时给多个 HTTP-FLV 客户端（和 HLS）时用 shared_ptr 共用一份，不拷贝
struct TimedAccessUnit {
    AccessUnit accessUnit;
    int64_t ptsUs = 0;           // 从 0 开始，按帧号算（第 n 帧 = n * 1000000 / fps）
    int64_t boardWallClockMs = 0; // 这一帧从码流来源出来时板子的墙上时间（getUnixTimeMs），浏览器算延迟用
};
using SharedTimedAccessUnit = std::shared_ptr<const TimedAccessUnit>;
