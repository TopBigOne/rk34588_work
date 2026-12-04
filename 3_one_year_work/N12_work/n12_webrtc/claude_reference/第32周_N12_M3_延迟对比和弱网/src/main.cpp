#include <cstdlib>
#include <string>
#include <vector>

#include <rtc/rtc.hpp>

#include "app/m0_libdatachannel_smoke.h"
#include "app/m1_connect_only.h"
#include "app/m2_send_video.h"
#include "app/m3_three_protocol_latency.h"
#include "common/log.h"
#include "common/stop_signal.h"

static const char *kTag = "main";

static void printUsage() {
    LOGI(kTag, "用法：n12_webrtc m0");
    LOGI(kTag, "      n12_webrtc m1 [stdin|ws] [保持秒数，0 = 到 Ctrl+C]");
    LOGI(kTag, "      n12_webrtc m2 camera|file [路径] [--no-pli-idr] [--baseline] [--bps N] [--gop N] [--rotation 0..3] [--seconds N]");
    LOGI(kTag, "      n12_webrtc m3 camera|file [路径] [--rtmp-url URL] [--drop-percent P] [M2 的参数]");
    LOGI(kTag, "环境变量 RTC_LOG=verbose|debug|info|warning（libdatachannel 自己的日志，默认 warning）");
}

static rtc::LogLevel readLibraryLogLevel() {
    const char *levelText = std::getenv("RTC_LOG");
    const std::string level = levelText ? levelText : "warning";
    if (level == "verbose") {
        return rtc::LogLevel::Verbose;
    }
    if (level == "debug") {
        return rtc::LogLevel::Debug;
    }
    if (level == "info") {
        return rtc::LogLevel::Info;
    }
    return rtc::LogLevel::Warning;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printUsage();
        return 1;
    }
    installStopSignalHandlers();
    rtc::InitLogger(readLibraryLogLevel());
    const std::string milestone = argv[1];
    int exitCode = 1;
    if (milestone == "m0") {
        exitCode = runM0LibdatachannelSmoke();
    } else if (milestone == "m1") {
        exitCode = runM1ConnectOnly(argc > 2 ? argv[2] : "stdin", argc > 3 ? std::atoi(argv[3]) : 0);
    } else if (milestone == "m2") {
        exitCode = runM2SendVideo(std::vector<std::string>(argv + 2, argv + argc));
    } else if (milestone == "m3") {
        exitCode = runM3ThreeProtocolLatency(std::vector<std::string>(argv + 2, argv + argc));
    } else {
        printUsage();
    }
    // libdatachannel 的后台线程要在 main 返回前清理掉，否则退出时可能卡住（推断，文档建议调用）
    rtc::Cleanup();
    return exitCode;
}
