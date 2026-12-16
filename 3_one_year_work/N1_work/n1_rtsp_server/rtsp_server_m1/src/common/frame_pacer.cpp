#include "common/frame_pacer.h"

#include <thread>

void FramePacer::start() {
    startTime = std::chrono::steady_clock::now();
}

void FramePacer::sleepUntilFrame(int64_t frameIndex, int framesPerSecond) {
    const auto frameOffset = std::chrono::microseconds(frameIndex * 1000000 / framesPerSecond);
    std::this_thread::sleep_until(startTime + frameOffset);
}
