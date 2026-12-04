// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/common/stop_signal.h
#pragma once

#include <atomic>
#include <csignal>

inline std::atomic<bool> &getStopRequestedFlag() {
    static std::atomic<bool> isStopRequested{false};
    return isStopRequested;
}

inline void installStopSignalHandlers() {
    auto onStopSignal = [](int) { getStopRequestedFlag().store(true); };
    std::signal(SIGINT, onStopSignal);
    std::signal(SIGTERM, onStopSignal);
    std::signal(SIGPIPE, SIG_IGN);
}

inline bool isStopRequested() { return getStopRequestedFlag().load(); }
