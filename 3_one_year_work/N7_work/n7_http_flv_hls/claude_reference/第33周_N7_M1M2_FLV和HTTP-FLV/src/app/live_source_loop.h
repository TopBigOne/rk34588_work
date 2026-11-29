#pragma once

#include <functional>

#include "pipeline/timed_access_unit.h"
#include "source/access_unit_source.h"

// 主线程的采集循环：读一帧 → 打上 PTS 和板子墙上时间 → 交给 onAccessUnit。
// 到 maxDurationSeconds（0 = 不限）或收到 Ctrl+C 退出；每 kStatsLogIntervalSeconds 秒调一次 onStatsTick
// 返回 0 = 正常结束，1 = 读帧出错
int runLiveSourceLoop(AccessUnitSource &source, int fps, int maxDurationSeconds,
                      const std::function<void(const SharedTimedAccessUnit &timedUnitPtr)> &onAccessUnit,
                      const std::function<void(int64_t frameCount)> &onStatsTick);
