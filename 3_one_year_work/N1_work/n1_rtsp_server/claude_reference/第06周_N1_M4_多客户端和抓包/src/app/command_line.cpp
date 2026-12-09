#include "app/command_line.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include "common/log.h"

static const char *const kTag = "CommandLine";

static void printUsage(const char *programName) {
    LOGE(kTag,
         "用法：%s m1 [文件] | m2 [文件] | m3|m4 file [文件] | m3|m4 camera [h264|h265]\n"
         "  开关：--loop --port N --drop-every N --initial-seq N --timestamp-jump-at N\n"
         "        --corrupt-sdp-sps --omit-fu-end-bit --close-after-half-response",
         programName);
}

bool parseCommandLine(int argc, char **argv, CommandLineOptions &outputOptions) {
    // 第 1 步 先挑出 -- 开头的开关，剩下的是位置参数
    std::vector<std::string> positionalArguments;
    FaultInjectionConfig &faultInjection = outputOptions.faultInjection;
    for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
        const char *argument = argv[argumentIndex];
        // 带一个数字的开关：取下一个参数
        auto readNumber = [&](int &outputNumber) {
            if (argumentIndex + 1 >= argc) {
                return false;
            }
            outputNumber = std::atoi(argv[++argumentIndex]);
            return true;
        };
        int portNumber = 0;
        bool isValid = true;
        if (strcmp(argument, "--loop") == 0) {
            outputOptions.shouldLoop = true;
        } else if (strcmp(argument, "--port") == 0) {
            isValid = readNumber(portNumber) && portNumber > 0 && portNumber < 65536;
            outputOptions.port = static_cast<uint16_t>(portNumber);
        } else if (strcmp(argument, "--drop-every") == 0) {
            isValid = readNumber(faultInjection.dropEveryNthPacket);
        } else if (strcmp(argument, "--initial-seq") == 0) {
            isValid = readNumber(faultInjection.initialSequenceNumber);
        } else if (strcmp(argument, "--timestamp-jump-at") == 0) {
            isValid = readNumber(faultInjection.timestampJumpAtFrameIndex);
        } else if (strcmp(argument, "--corrupt-sdp-sps") == 0) {
            faultInjection.shouldCorruptSdpSps = true;
        } else if (strcmp(argument, "--omit-fu-end-bit") == 0) {
            faultInjection.shouldOmitFuEndBit = true;
        } else if (strcmp(argument, "--close-after-half-response") == 0) {
            faultInjection.shouldCloseAfterHalfResponse = true;
        } else if (strncmp(argument, "--", 2) == 0) {
            isValid = false;
        } else {
            positionalArguments.emplace_back(argument);
        }
        if (!isValid) {
            LOGE(kTag, "开关不对：%s", argument);
            printUsage(argv[0]);
            return false;
        }
    }

    // 第 2 步 位置参数：里程碑 → （m3/m4）源类型 → 文件路径或编码格式
    size_t positionIndex = 0;
    if (positionIndex < positionalArguments.size()) {
        outputOptions.milestoneName = positionalArguments[positionIndex++];
    }
    const bool hasSourceType = outputOptions.milestoneName == "m3" || outputOptions.milestoneName == "m4";
    if (hasSourceType && positionIndex < positionalArguments.size()) {
        outputOptions.sourceType = positionalArguments[positionIndex++];
    }
    if (positionIndex < positionalArguments.size()) {
        if (hasSourceType && outputOptions.sourceType == "camera") {
            outputOptions.cameraCodecName = positionalArguments[positionIndex++];
        } else {
            outputOptions.filePath = positionalArguments[positionIndex++];
        }
    }
    if (hasSourceType && outputOptions.sourceType != "file" && outputOptions.sourceType != "camera") {
        printUsage(argv[0]);
        return false;
    }
    return true;
}

void printFaultInjectionConfig(const FaultInjectionConfig &faultInjection) {
    std::string enabledFaults;
    if (faultInjection.dropEveryNthPacket > 0) {
        enabledFaults += " 每 " + std::to_string(faultInjection.dropEveryNthPacket) + " 个包丢 1 个;";
    }
    if (faultInjection.initialSequenceNumber >= 0) {
        enabledFaults += " 初始 seq=" + std::to_string(faultInjection.initialSequenceNumber) + ";";
    }
    if (faultInjection.timestampJumpAtFrameIndex >= 0) {
        enabledFaults += " 第 " + std::to_string(faultInjection.timestampJumpAtFrameIndex) + " 帧起时间戳 +90000;";
    }
    if (faultInjection.shouldCorruptSdpSps) {
        enabledFaults += " SDP 的 SPS 是坏的;";
    }
    if (faultInjection.shouldOmitFuEndBit) {
        enabledFaults += " FU 最后一片不置 E;";
    }
    if (faultInjection.shouldCloseAfterHalfResponse) {
        enabledFaults += " DESCRIBE 回复发一半就断开;";
    }
    if (enabledFaults.empty()) {
        LOGI(kTag, "故障注入：无");
    } else {
        LOGW(kTag, "故障注入：%s", enabledFaults.c_str());
    }
}
