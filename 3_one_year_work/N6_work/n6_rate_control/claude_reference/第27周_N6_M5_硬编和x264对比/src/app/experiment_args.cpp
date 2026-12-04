#include "app/experiment_args.h"

#include <charconv>
#include <cstdio>
#include <cstring>

// 不用 atoi / strtol：工具链 glibc 头文件是 2.38，C++20 下会变成 __isoc23_strtol，板子的 glibc 没有（N4 踩过）
static bool parseInt(const char *text, int &value) {
    const char *textEnd = text + strlen(text);
    auto [parsedEnd, errorCode] = std::from_chars(text, textEnd, value);
    return errorCode == std::errc() && parsedEnd == textEnd;
}

static bool parseRateControlMode(const char *text, RateControlMode &rcMode) {
    if (strcmp(text, "cbr") == 0) {
        rcMode = RateControlMode::Cbr;
    } else if (strcmp(text, "vbr") == 0) {
        rcMode = RateControlMode::Vbr;
    } else if (strcmp(text, "avbr") == 0) {
        rcMode = RateControlMode::Avbr;
    } else if (strcmp(text, "fixqp") == 0) {
        rcMode = RateControlMode::FixQp;
    } else {
        return false;
    }
    return true;
}

const char *getRateControlModeName(RateControlMode rcMode) {
    switch (rcMode) {
    case RateControlMode::Cbr:
        return "cbr";
    case RateControlMode::Vbr:
        return "vbr";
    case RateControlMode::Avbr:
        return "avbr";
    case RateControlMode::FixQp:
        return "fixqp";
    }
    return "unknown";
}

bool parseExperimentArgs(int argc, char **argv, ExperimentConfig &config, std::string &errorMessage) {
    if (argc < 2) {
        errorMessage = "缺少子命令";
        return false;
    }
    const char *commandName = argv[1];
    if (strcmp(commandName, "capture") == 0) {
        config.command = ExperimentCommand::Capture;
    } else if (strcmp(commandName, "encode") == 0) {
        config.command = ExperimentCommand::MppEncode;
    } else if (strcmp(commandName, "x264") == 0) {
        config.command = ExperimentCommand::X264Encode;
    } else if (strcmp(commandName, "readonly") == 0) {
        config.command = ExperimentCommand::ReadOnlyBaseline;
    } else if (strcmp(commandName, "help") == 0 || strcmp(commandName, "--help") == 0) {
        config.command = ExperimentCommand::Help;
        return true;
    } else {
        errorMessage = std::string("不认识的子命令：") + commandName;
        return false;
    }

    for (int argIndex = 2; argIndex < argc; ++argIndex) {
        const std::string key = argv[argIndex];
        // 先处理不带值的开关
        if (key == "--smart-gop") {
            config.isSmartGopEnabled = true;
            continue;
        }

        if (argIndex + 1 >= argc) {
            errorMessage = key + " 后面缺少值";
            return false;
        }
        const char *value = argv[++argIndex];

        // 字符串参数
        if (key == "--name") {
            config.runName = value;
            continue;
        }
        if (key == "--summary") {
            config.summaryPath = value;
            continue;
        }
        if (key == "--device") {
            config.devicePath = value;
            continue;
        }
        if (key == "--input") {
            config.inputPath = value;
            continue;
        }
        if (key == "--output") {
            config.outputPath = value;
            continue;
        }
        if (key == "--stats") {
            config.statsPath = value;
            continue;
        }
        if (key == "--preset") {
            config.presetName = value;
            continue;
        }
        if (key == "--x264-codec") {
            config.x264CodecName = value;
            continue;
        }
        if (key == "--fault") {
            bool isKnownFault = false;
            for (const char *faultName : kFaultNames) {
                isKnownFault = isKnownFault || strcmp(value, faultName) == 0;
            }
            if (!isKnownFault) {
                errorMessage = std::string("不认识的 --fault：") + value;
                return false;
            }
            config.faultName = value;
            continue;
        }
        if (key == "--codec") {
            if (strcmp(value, "h264") == 0) {
                config.isHevc = false;
            } else if (strcmp(value, "h265") == 0) {
                config.isHevc = true;
            } else {
                errorMessage = std::string("--codec 只能是 h264 / h265：") + value;
                return false;
            }
            continue;
        }
        if (key == "--rc") {
            if (!parseRateControlMode(value, config.rcMode)) {
                errorMessage = std::string("--rc 只能是 cbr / vbr / avbr / fixqp：") + value;
                return false;
            }
            continue;
        }

        // 整数参数
        int *intTarget = nullptr;
        if (key == "--frames") {
            intTarget = config.command == ExperimentCommand::Capture ? &config.captureFrameCount : &config.maxFrameCount;
        } else if (key == "--warmup") {
            intTarget = &config.warmupFrameCount;
        } else if (key == "--width") {
            intTarget = &config.width;
        } else if (key == "--height") {
            intTarget = &config.height;
        } else if (key == "--fps") {
            intTarget = &config.fps;
        } else if (key == "--loop") {
            intTarget = &config.loopCount;
        } else if (key == "--bps") {
            intTarget = &config.targetBps;
        } else if (key == "--bps-max") {
            intTarget = &config.maxBps;
        } else if (key == "--bps-min") {
            intTarget = &config.minBps;
        } else if (key == "--gop") {
            intTarget = &config.gopFrameCount;
        } else if (key == "--qp") {
            intTarget = &config.fixedQp;
        } else if (key == "--vi-len") {
            intTarget = &config.virtualIntraIntervalFrameCount;
        } else if (key == "--threads") {
            intTarget = &config.threadCount;
        }
        if (intTarget == nullptr) {
            errorMessage = "不认识的参数：" + key;
            return false;
        }
        if (!parseInt(value, *intTarget)) {
            errorMessage = key + " 的值不是整数：" + value;
            return false;
        }
    }

    // 检查必填项和取值范围
    if (config.width <= 0 || config.height <= 0 || config.width % 2 != 0 || config.height % 2 != 0) {
        errorMessage = "宽高必须是正的偶数";
        return false;
    }
    if (config.fps <= 0 || config.loopCount <= 0 || config.maxFrameCount < 0 || config.gopFrameCount < 0) {
        errorMessage = "--fps、--loop 要大于 0，--frames、--gop 不能是负数";
        return false;
    }
    const bool isEncodeCommand =
        config.command == ExperimentCommand::MppEncode || config.command == ExperimentCommand::X264Encode;
    if (config.outputPath.empty() && config.command != ExperimentCommand::ReadOnlyBaseline) {
        errorMessage = "缺少 --output";
        return false;
    }
    if ((isEncodeCommand || config.command == ExperimentCommand::ReadOnlyBaseline) && config.inputPath.empty()) {
        errorMessage = "缺少 --input";
        return false;
    }
    if (config.rcMode == RateControlMode::FixQp && (config.fixedQp < 0 || config.fixedQp > 51)) {
        errorMessage = "--qp 要在 0～51";
        return false;
    }
    if (config.command == ExperimentCommand::X264Encode) {
        if (config.rcMode == RateControlMode::Avbr || config.isSmartGopEnabled || config.isHevc) {
            errorMessage = "x264 只支持 --rc cbr / vbr / fixqp，不支持 --smart-gop、--codec h265";
            return false;
        }
        if (!config.faultName.empty()) {
            errorMessage = "--fault 只对 encode（MPP）有效";
            return false;
        }
    }
    if (config.isSmartGopEnabled &&
        (config.virtualIntraIntervalFrameCount < 1 || config.gopFrameCount <= config.virtualIntraIntervalFrameCount)) {
        errorMessage = "--smart-gop 时要 1 <= --vi-len < --gop";
        return false;
    }
    if (config.runName.empty()) {
        config.runName = config.outputPath.empty() ? "readonly" : config.outputPath;
    }
    return true;
}

void printExperimentUsage() {
    printf("用法：\n"
           "  n6_rate_control capture --output /userdata/n6/static_1080p.nv12 [--device /dev/video22]\n"
           "                          [--width 1920 --height 1080 --frames 300 --warmup 30]\n"
           "  n6_rate_control encode  --input x.nv12 --output x.h264 [--stats x.csv --summary summary.csv --name 名字]\n"
           "                          [--width 1920 --height 1080 --fps 30 --loop 1 --frames 0 --codec h264|h265]\n"
           "                          [--rc cbr|vbr|avbr|fixqp --bps 4000000 --bps-max 0 --bps-min 0 --gop 60 --qp 28]\n"
           "                          [--smart-gop --vi-len 30] [--fault bps-kbps|fixqp-init-only|rc-number-2]\n"
           "  n6_rate_control x264    （参数同 encode，--rc 只能 cbr|vbr|fixqp）[--preset veryfast --threads 0]\n"
           "  n6_rate_control readonly --input x.nv12 [--loop 1 --summary s.csv --name 名字]   只读文件 + 拷贝，量 CPU 基线\n");
}
