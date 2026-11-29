#include "playback/playback_clock.h"

#include <climits>
#include <utility>

PlaybackClock::PlaybackClock(SteadyTimeSource requestedSteadyTimeSource)
    : steadyTimeSource(std::move(requestedSteadyTimeSource)) {}

void PlaybackClock::start(int64_t startPositionMs) {
    anchorPositionUs = startPositionMs * 1000;
    anchorSteadyUs = steadyTimeSource();
}

int64_t PlaybackClock::getPositionUs() const {
    if (paused) {
        return anchorPositionUs;
    }
    const int64_t elapsedSteadyUs = steadyTimeSource() - anchorSteadyUs;
    return anchorPositionUs + static_cast<int64_t>(static_cast<double>(elapsedSteadyUs) * rate);
}

void PlaybackClock::reanchor() {
    anchorPositionUs = getPositionUs();
    anchorSteadyUs = steadyTimeSource();
}

void PlaybackClock::setRate(double requestedRate) {
    if (requestedRate <= 0.0) {
        return;
    }
    reanchor(); // 必须在改 rate 之前：前面这段时间按旧倍速算
    rate = requestedRate;
}

void PlaybackClock::setPaused(bool shouldPause) {
    if (shouldPause == paused) {
        return;
    }
    reanchor(); // 暂停：位置定在这里；继续：从现在开始重新计时
    paused = shouldPause;
}

void PlaybackClock::jumpTo(int64_t newPositionMs) { jumpToUs(newPositionMs * 1000); }

void PlaybackClock::jumpToUs(int64_t newPositionUs) {
    anchorPositionUs = newPositionUs;
    anchorSteadyUs = steadyTimeSource();
}

int64_t PlaybackClock::computeWaitUs(int64_t targetPositionUs) const {
    if (paused) {
        return INT64_MAX;
    }
    return static_cast<int64_t>(static_cast<double>(targetPositionUs - getPositionUs()) / rate);
}
