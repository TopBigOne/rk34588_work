// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/common/stop_signal.h
// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/common/stop_signal.h
// Ctrl+C / kill 时让主循环退出，而不是直接杀掉进程（要先关 HTTP 连接、写完最后一个分片）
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
    // 浏览器关掉标签页后再往它的 socket 写，内核会发 SIGPIPE，默认动作是杀进程；忽略后 send 返回 -1（EPIPE）
    std::signal(SIGPIPE, SIG_IGN);
}

inline bool isStopRequested() { return getStopRequestedFlag().load(); }
