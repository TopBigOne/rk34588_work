#include "app/m4_playback_ui.h"

#include <QApplication>
#include <QPixmap>
#include <QTimer>
#include <cstdlib>
#include <thread>

#include "common/log.h"
#include "ui/playback_window.h"

static const char *const kTag = "M4";

int runM4PlaybackUi(int argc, char **argv, const std::string &databaseFilePath, int channelIndex, int64_t startTimeMs) {
    QApplication application(argc, argv);
    PlaybackWindow playbackWindow(databaseFilePath, channelIndex, startTimeMs);
    playbackWindow.showFullScreen();

    if (std::getenv("N4_UI_DEMO") != nullptr) {
        playbackWindow.runDemoSequence();
    }
    const char *screenshotPath = std::getenv("N4_SCREENSHOT_PATH");
    QTimer screenshotTimer;
    int screenshotIndex = 0;
    if (screenshotPath != nullptr) {
        const char *intervalText = std::getenv("N4_SCREENSHOT_INTERVAL_MS");
        screenshotTimer.setInterval(intervalText != nullptr ? std::atoi(intervalText) : 3000);
        QObject::connect(&screenshotTimer, &QTimer::timeout, [&] {
            // grab()：把窗口重画到一张 QPixmap 上（只截我们自己的窗口，不需要 weston 的截图权限）。
            // PNG 编码放到别的线程：在 UI 线程里存 1080×1920 的 PNG 要卡 0.5 秒左右，期间画面积压被丢（2026-11-29 上板实测）
            const QString outputPath = QString("%1_%2.png").arg(screenshotPath).arg(screenshotIndex++, 2, 10, QChar('0'));
            const QImage screenshotImage = playbackWindow.grab().toImage();
            std::thread([screenshotImage, outputPath] {
                const bool isSaved = screenshotImage.save(outputPath);
                LOGI(kTag, "截图 %s %s", outputPath.toUtf8().constData(), isSaved ? "已保存" : "保存失败");
            }).detach();
        });
        screenshotTimer.start();
    }
    return application.exec();
}
