#include <string>
#include <vector>

#include "app/probe_rtsp_channels.h"
#include "common/log.h"
#include "config/nvr_config.h"

#ifdef N5_BOARD_BUILD
// 第 19 周只有声明，第 20 周实现。include 进来是为了让骨架编译时就检查这些声明能编过
#include "app/nvr_app.h"
#endif

static const char *const kTag = "main";

// 数字自己解析，不用 std::stoi（原因见 nvr_config.cpp 开头）
static bool parsePositiveInt(const char *text, int &outputValue) {
    int value = 0;
    if (*text == '\0') {
        return false;
    }
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9' || value > 100000000) {
            return false;
        }
        value = value * 10 + (*text - '0');
    }
    outputValue = value;
    return value > 0;
}

static void printUsage() {
    LOGI(kTag, "用法：");
    LOGI(kTag, "  n5_mini_nvr probe <秒数> <url> [url...]    同时拉几路，每 5 秒打印帧数、码率（开工第 A 步）");
    LOGI(kTag, "  n5_mini_nvr check-config <配置文件>          读配置、校验、打印 4 路计划");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printUsage();
        return 1;
    }
    const std::string command = argv[1];
    if (command == "probe" && argc >= 4) {
        int durationSeconds = 0;
        if (!parsePositiveInt(argv[2], durationSeconds)) {
            LOGE(kTag, "秒数不对：%s", argv[2]);
            return 1;
        }
        return runProbeRtspChannels(std::vector<std::string>(argv + 3, argv + argc), durationSeconds, 2000);
    }
    if (command == "check-config" && argc == 3) {
        NvrConfig config;
        if (!loadNvrConfig(argv[2], config)) {
            return 1;
        }
        printNvrConfig(config);
        LOGI(kTag, "配置没问题");
        return 0;
    }
    printUsage();
    return 1;
}
