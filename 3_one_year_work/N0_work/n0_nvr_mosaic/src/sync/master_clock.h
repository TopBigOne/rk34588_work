//
// Created by DEV on 2026/12/5.
//

#pragma once
#include <cstdint>
class MasterClock {
public:
    void start();
    bool isStarted() const {
        return isClockStarted;
    }
    int64_t getPositionUs() const;

    void sleepUtilPositionUs(int64_t targetPositionUs);

private:
    static int64_t getMonotonicNowUs();
    bool isClockStarted      = false;
    int64_t startMonotonicUs = 0;
};
