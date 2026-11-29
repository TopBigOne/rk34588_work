#include <cstdlib>
#include <string>

#include "app/app_config.h"
#include "app/m2_capture_encode.h"
#include "app/m2_read_sensor.h"
#include "common/log.h"
#include "common/stop_signal.h"

static const char *kTag = "main";

static void printUsage() {
    LOGI(kTag, "用法：n13_camera_pipeline chipid");
    LOGI(kTag, "      n13_camera_pipeline sensorregs [sensor 子设备，默认 %s] [次数，默认 10]", kDefaultSensorSubdevPath);
    LOGI(kTag, "      n13_camera_pipeline capture <video 节点> <帧数> <输出.h264> [宽 高，默认 1920 1080]");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printUsage();
        return 1;
    }
    installStopSignalHandlers();
    const std::string command = argv[1];
    if (command == "chipid") {
        return runM2ReadChipId();
    }
    if (command == "sensorregs") {
        return runM2WatchSensorRegisters(argc > 2 ? argv[2] : kDefaultSensorSubdevPath, argc > 3 ? std::atoi(argv[3]) : 10);
    }
    if (command == "capture" && argc >= 5) {
        const int requestedWidth = argc >= 7 ? std::atoi(argv[5]) : 1920;
        const int requestedHeight = argc >= 7 ? std::atoi(argv[6]) : 1080;
        return runM2CaptureEncode(argv[2], std::atoi(argv[3]), argv[4], requestedWidth, requestedHeight);
    }
    printUsage();
    return 1;
}
