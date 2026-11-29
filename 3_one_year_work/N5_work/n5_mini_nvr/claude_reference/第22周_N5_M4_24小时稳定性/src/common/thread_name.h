// 给当前线程起名字：top -H、perf、gdb 里看到的就是这个名字，不再是 29 个一样的 n5_mini_nvr（M3 性能分析加的）
#pragma once

#include <pthread.h>
#include <string>

// Linux 线程名最长 15 个字符（加结尾的 0 共 16 字节），超长截断
inline void setCurrentThreadName(const std::string &threadName) {
    const std::string shortName = threadName.substr(0, 15);
#ifdef __APPLE__
    pthread_setname_np(shortName.c_str());
#else
    pthread_setname_np(pthread_self(), shortName.c_str());
#endif
}
