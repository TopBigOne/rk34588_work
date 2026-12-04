#include <csignal>
#include <string>
#include <vector>

#include "app/probe_rtsp_channels.h"
#include "common/log.h"
#include "config/nvr_config.h"

#ifdef N5_BOARD_BUILD
#include <QApplication>

#include "common/thread_name.h"
#include <QTimer>
#include <atomic>

#include "app/nvr_app.h"
#include "ui/nvr_window.h"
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
#ifdef N5_BOARD_BUILD
    LOGI(kTag, "  n5_mini_nvr run <配置文件>                   4 路录像 + 2×2 预览 + 检测（Ctrl+C / kill 正常退出）");
#endif
}

#ifdef N5_BOARD_BUILD
// 信号处理函数里只能做很少的事（不能加锁、不能调 Qt）：只设一个标志，主线程的定时器去看它
static std::atomic<bool> g_isExitRequested{false};

static void onExitSignal(int) {
    g_isExitRequested = true;
}

static int runNvr(int argc, char *argv[], const NvrConfig &config) {
    setCurrentThreadName("qt-main");
    QApplication application(argc, argv);
    NvrWindow window;
    window.showFullScreen();

    NvrApp nvrApp(config);
    if (!nvrApp.start([&window](const RgbxPicture &mosaicPicture) { window.postMosaicPicture(mosaicPicture); })) {
        return 1;
    }

    // SIGINT：Ctrl+C；SIGTERM：kill；SIGHUP：adb shell 断开（run_on_board_with_mac.sh stop 用 SIGINT）
    struct sigaction exitAction = {};
    exitAction.sa_handler = onExitSignal;
    sigaction(SIGINT, &exitAction, nullptr);
    sigaction(SIGTERM, &exitAction, nullptr);
    sigaction(SIGHUP, &exitAction, nullptr);

    QTimer exitCheckTimer;
    QObject::connect(&exitCheckTimer, &QTimer::timeout, [&application] {
        if (g_isExitRequested) {
            application.quit();
        }
    });
    exitCheckTimer.start(100);
    QTimer statusTimer;
    QObject::connect(&statusTimer, &QTimer::timeout,
                     [&window, &nvrApp] { window.setStatusText(QString::fromStdString(nvrApp.buildStatusText())); });
    statusTimer.start(1000);
    QTimer statsTimer;
    QObject::connect(&statsTimer, &QTimer::timeout, [&nvrApp, &window] {
        nvrApp.printStats();
        LOGI(kTag, "界面来不及显示、丢掉的拼图 %lld 张", static_cast<long long>(window.getDroppedPictureCount()));
    });
    statsTimer.start(10000);

    application.exec();
    LOGI(kTag, "收到退出信号，开始按顺序停");
    nvrApp.stop();
    return 0;
}
#endif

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
    if ((command == "check-config" || command == "run") && argc == 3) {
        NvrConfig config;
        if (!loadNvrConfig(argv[2], config)) {
            return 1;
        }
        printNvrConfig(config);
        if (command == "check-config") {
            LOGI(kTag, "配置没问题");
            return 0;
        }
#ifdef N5_BOARD_BUILD
        return runNvr(argc, argv, config);
#else
        LOGE(kTag, "run 只能在板子上跑（要 MPP、RGA、NPU、Qt）");
        return 1;
#endif
    }
    printUsage();
    return 1;
}
