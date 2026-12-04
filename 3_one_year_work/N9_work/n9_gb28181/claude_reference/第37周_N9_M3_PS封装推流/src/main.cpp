#include <cstring>
#include <string>

#include "app/app_config.h"
#include "app/m2_register_keepalive.h"
#include "app/m3_live_push.h"
#include "app/m3_write_ps_file.h"
#include "common/log.h"
#include "common/text_utils.h"

static const char *const kTag = "Main";

static void printUsage(const char *programName) {
    LOGE(kTag,
         "用法：\n"
         "  %s m2 平台IP [平台SIP端口] [密码] [-v]\n"
         "  %s m3file [输入.h264] [输出.ps]\n"
         "  %s m3 平台IP [平台SIP端口] [密码] [-v] [--input 输入.h264] [--drop N]\n"
         "  %s m3rtp 收流IP 收流端口 [秒数] [--input 输入.h264]\n"
         "  -v：打印 SIP 报文全文；--drop N：每 N 个 RTP 包丢 1 个（故障注入）",
         programName, programName, programName, programName);
}

int main(int argc, char **argv) {
    const char *milestoneName = argc > 1 ? argv[1] : "";
    bool shouldLogSipText = false;
    std::string inputPath = kDefaultInputPath;
    int dropEveryNthPacket = 0;
    int positionalCount = 0;
    const char *positionalArgs[8] = {};
    for (int argIndex = 2; argIndex < argc; ++argIndex) {
        if (std::strcmp(argv[argIndex], "-v") == 0) {
            shouldLogSipText = true;
        } else if (std::strcmp(argv[argIndex], "--input") == 0 && argIndex + 1 < argc) {
            inputPath = argv[++argIndex];
        } else if (std::strcmp(argv[argIndex], "--drop") == 0 && argIndex + 1 < argc) {
            if (!parseIntText(argv[++argIndex], dropEveryNthPacket)) {
                LOGE(kTag, "--drop 后面要跟数字");
                return 1;
            }
        } else if (positionalCount < 8) {
            positionalArgs[positionalCount++] = argv[argIndex];
        }
    }

    const bool isM2 = std::strcmp(milestoneName, "m2") == 0;
    const bool isM3 = std::strcmp(milestoneName, "m3") == 0;
    if ((isM2 || isM3) && positionalCount >= 1) {
        int platformPort = kPlatformSipPort;
        if (positionalCount >= 2 && !parseIntText(positionalArgs[1], platformPort)) {
            LOGE(kTag, "端口不对：%s", positionalArgs[1]);
            return 1;
        }
        const std::string password = positionalCount >= 3 ? positionalArgs[2] : kSipPassword;
        GbDeviceConfig config = makeDefaultDeviceConfig(positionalArgs[0], platformPort, password);
        config.shouldLogSipText = shouldLogSipText;
        config.dropEveryNthRtpPacket = dropEveryNthPacket;
        return isM2 ? runM2RegisterKeepalive(config) : runM3LivePush(config, inputPath);
    }
    if (std::strcmp(milestoneName, "m3file") == 0) {
        return runM3WritePsFile(positionalCount >= 1 ? positionalArgs[0] : kDefaultInputPath,
                                positionalCount >= 2 ? positionalArgs[1] : kDefaultPsOutputPath);
    }
    if (std::strcmp(milestoneName, "m3rtp") == 0 && positionalCount >= 2) {
        int receiverPort = 0;
        int durationSeconds = 30;
        if (!parseIntText(positionalArgs[1], receiverPort) ||
            (positionalCount >= 3 && !parseIntText(positionalArgs[2], durationSeconds))) {
            printUsage(argv[0]);
            return 1;
        }
        return runM3DirectRtpPush(positionalArgs[0], receiverPort, inputPath, durationSeconds);
    }
    printUsage(argv[0]);
    return 1;
}
