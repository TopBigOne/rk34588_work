#pragma once

#include <cstdint>
#include <functional>

#include "common/time_utils.h"

// 播放位置：墙上时间轴（Unix 微秒）上的一个点，按单调时钟 × 倍速往前走。
// 只在回放线程里用，不加锁
class PlaybackClock {
public:
    using SteadyTimeSource = std::function<int64_t()>; // 返回单调时钟微秒；测试时换成假时钟
    explicit PlaybackClock(SteadyTimeSource requestedSteadyTimeSource = getSteadyTimeUs);

    void start(int64_t startPositionMs);
    int64_t getPositionUs() const; // = 起点 + (单调时钟走过的时间 × 倍速)；暂停时不动
    int64_t getPositionMs() const { return getPositionUs() / 1000; }
    void setRate(double requestedRate); // 改倍速前先把当前位置记成新起点，位置不跳
    void setPaused(bool shouldPause);
    void jumpTo(int64_t newPositionMs); // seek、跳空档
    void jumpToUs(int64_t newPositionUs);

    double getRate() const { return rate; }
    bool isPaused() const { return paused; }
    // 位置走到 targetPositionUs 还要多少单调时钟微秒（已经过了返回 ≤ 0）；暂停时返回 INT64_MAX
    int64_t computeWaitUs(int64_t targetPositionUs) const;

private:
    void reanchor(); // 当前位置记成新起点

    SteadyTimeSource steadyTimeSource;
    int64_t anchorPositionUs = 0; // 起点：墙上时间轴位置
    int64_t anchorSteadyUs = 0;   // 起点对应的单调时钟
    double rate = 1.0;
    bool paused = false;
};
