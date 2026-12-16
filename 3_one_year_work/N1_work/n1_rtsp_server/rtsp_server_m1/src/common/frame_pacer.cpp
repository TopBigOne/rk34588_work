#include "common/frame_pacer.h"

#include <thread>

// 两个函数的说明见 frame_pacer.h
void FramePacer::start() {
    // steady_clock：单调时钟，只往前走，不受系统改时间（NTP 校时、手动改钟）影响，适合算时间间隔
    startTime = std::chrono::steady_clock::now();
}

void FramePacer::sleepUntilFrame(int64_t frameIndex, int framesPerSecond) {
    // 第 k 帧的时刻 = 起点 + k × 1000000 / fps 微秒（30 fps 时第 30 帧在 1 秒处）；
    // sleep_until 睡到这个绝对时刻，时刻已经过了就立即返回
    const auto frameOffset = std::chrono::microseconds(frameIndex * 1000000 / framesPerSecond);
    std::this_thread::sleep_until(startTime + frameOffset);
}
