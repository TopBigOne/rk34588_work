#pragma once

#include <cstdint>
#include <string>

// 一次编码的汇总，追加到 summary.csv 一行；脚本和 mac_report.py 按表头取列
struct RunSummary {
    std::string runName;
    std::string encoderName;  // mpp / x264
    std::string inputName;    // 输入文件名（不带目录）
    std::string codecName;    // h264 / h265
    std::string rcModeName;   // cbr / vbr / avbr / fixqp
    int targetBps = 0;
    int gopFrameCount = 0;
    int fixedQp = -1;         // 不是 FIXQP 时写 -1
    int loopCount = 1;
    int fps = 30;
    int frameCount = 0;
    int keyFrameCount = 0;
    int64_t totalBytes = 0;   // 输出文件大小（含码流头）
    double actualBps = 0;     // totalBytes × 8 ÷ (frameCount ÷ fps)
    double averageQp = -1;    // 各帧平均 QP 的平均；没有就是 -1
    double wallSeconds = 0;   // 编码循环的墙钟时间（不含 init）
    double cpuSeconds = 0;    // 同一段时间里进程花的 CPU 时间
    double averageEncodeMs = 0;
    double maxEncodeMs = 0;
    bool isSmartGopEnabled = false;
    int virtualIntraIntervalFrameCount = 0;
    std::string presetName = "-"; // x264 的 preset；MPP 写 -
};

// 文件不存在时先写表头。多个进程不会同时写同一个文件（脚本一次跑一个）
bool appendRunSummary(const char *summaryPath, const RunSummary &summary);
