#include <cstdlib>
#include <string>

extern "C" {
#include <libavformat/avformat.h>
}
#include <libxml/parser.h>

#include "app/app_config.h"
#include "app/m1_discover_devices.h"
#include "app/m2_get_stream_uris.h"
#include "common/log.h"
#include "common/stop_signal.h"

static const char *kTag = "main";

static void printUsage() {
    LOGI(kTag, "用法：n8_onvif m1 [--target 设备IP] [--wait-ms N]          不给 --target 就发组播");
    LOGI(kTag, "      n8_onvif m2 [--target 设备IP] [--wait-ms N] [--user U] [--password P] [--clock-skew 秒] [--no-stream]");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printUsage();
        return 1;
    }
    installStopSignalHandlers(); // 里面忽略了 SIGPIPE：对方先关连接时 send 返回错误，不杀进程
    xmlInitParser();
    avformat_network_init();
    M2Options options;
    options.userName = kDefaultOnvifUserName;
    options.password = kDefaultOnvifPassword;
    options.probeWaitMs = kDefaultProbeWaitMs;
    for (int argIndex = 2; argIndex < argc; ++argIndex) {
        const std::string argument = argv[argIndex];
        const bool hasValue = argIndex + 1 < argc;
        if (argument == "--target" && hasValue) {
            options.probeTargetAddress = argv[++argIndex];
        } else if (argument == "--wait-ms" && hasValue) {
            options.probeWaitMs = std::atoi(argv[++argIndex]);
        } else if (argument == "--user" && hasValue) {
            options.userName = argv[++argIndex];
        } else if (argument == "--password" && hasValue) {
            options.password = argv[++argIndex];
        } else if (argument == "--clock-skew" && hasValue) {
            options.clockSkewSeconds = std::atoll(argv[++argIndex]);
        } else if (argument == "--no-stream") {
            options.shouldProbeStream = false;
        } else {
            printUsage();
            return 1;
        }
    }
    const std::string milestone = argv[1];
    int exitCode = 1;
    if (milestone == "m1") {
        exitCode = runM1DiscoverDevices(options.probeTargetAddress, options.probeWaitMs);
    } else if (milestone == "m2") {
        exitCode = runM2GetStreamUris(options);
    } else {
        printUsage();
    }
    avformat_network_deinit();
    xmlCleanupParser();
    return exitCode;
}
