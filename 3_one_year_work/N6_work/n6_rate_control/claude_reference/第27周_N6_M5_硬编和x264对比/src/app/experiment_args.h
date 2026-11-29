#pragma once

#include <string>

enum class ExperimentCommand { Help, Capture, MppEncode, X264Encode, ReadOnlyBaseline };

// 自己的枚举，不直接用 MppEncRcMode：参数解析不依赖 MPP，Mac 上也能编、能测
enum class RateControlMode { Cbr, Vbr, Avbr, FixQp };

struct ExperimentConfig {
    ExperimentCommand command = ExperimentCommand::Help;
    std::string runName;     // --name，写进汇总 CSV 的第一列
    std::string summaryPath; // --summary，每跑完一次追加一行；空 = 不写

    // capture
    std::string devicePath = "/dev/video22";
    int captureFrameCount = 300;
    int warmupFrameCount = 30; // 开头丢掉的帧：等自动曝光稳定

    // 输入、输出
    std::string inputPath;  // 原始 NV12，每行正好 width 字节
    std::string outputPath; // capture：.nv12；encode：.h264 / .h265
    std::string statsPath;  // 每帧一行的 CSV；空 = 不写
    int width = 1920;
    int height = 1080;
    int fps = 30;
    int loopCount = 1;     // 输入文件循环读几遍
    int maxFrameCount = 0; // 最多编几帧，0 = 读完为止

    // 编码参数
    bool isHevc = false;
    RateControlMode rcMode = RateControlMode::Cbr;
    int targetBps = 4 * 1000 * 1000;
    int maxBps = 0; // 0 = 按 mpi_enc_test.c 的默认比例
    int minBps = 0;
    int gopFrameCount = 60;
    int fixedQp = 28; // 只在 FIXQP 时用
    bool isSmartGopEnabled = false;          // --smart-gop
    int virtualIntraIntervalFrameCount = 30; // --vi-len，只在 --smart-gop 时用

    // x264（第 27 周）
    std::string presetName = "veryfast"; // --preset ultrafast / veryfast / medium ...
    int threadCount = 0;                 // --threads，0 = x264 自己按核数定
    std::string x264CodecName = "libx264"; // --x264-codec，只有 Mac 测试才改（Mac 的 FFmpeg 没有 libx264）

    // 故障注入（第 27 周，只对 encode 有效）：故意把一个参数设错，让人只看 CSV 和 ffprobe 找原因。
    // 汇总里记的还是“以为设的”参数。取值见 kFaultNames
    std::string faultName;
};

// bps-kbps：以为 rc:bps_target 的单位是 kbps，4 Mbps 写成了 4000
// fixqp-init-only：FIXQP 只设了 rc:qp_init，没设 min / max
// rc-number-2：想用 AVBR，照 mpi_enc_utils.c 第 295 行那条写错的提示（2:avbr）把 rc:mode 写成了 2
inline const char *const kFaultNames[] = {"bps-kbps", "fixqp-init-only", "rc-number-2"};

// 用法：n6_rate_control <capture|encode> --key value ...
// 失败时 errorMessage 写原因，返回 false
bool parseExperimentArgs(int argc, char **argv, ExperimentConfig &config, std::string &errorMessage);

const char *getRateControlModeName(RateControlMode rcMode);

void printExperimentUsage();
