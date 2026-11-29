#pragma once

// 进程 CPU 时间（所有线程的用户态 + 内核态）和墙钟时间。
// CPU 秒 ÷ 墙钟秒 = 平均占了几个核（8 核满载 = 8.0，报告里写成 800%）
// 计划写的是读 /proc/self/stat，这里用 getrusage(RUSAGE_SELF)：结果一样，Mac 上也能用
class ProcessCpuMeter {
public:
    void start();
    double getCpuSecondsSinceStart() const;
    double getWallSecondsSinceStart() const;

private:
    static double readProcessCpuSeconds();

    double startCpuSeconds = 0;
    double startWallMs = 0;
};
