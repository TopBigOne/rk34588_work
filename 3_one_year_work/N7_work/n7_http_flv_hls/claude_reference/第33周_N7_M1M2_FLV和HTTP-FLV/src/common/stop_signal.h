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
