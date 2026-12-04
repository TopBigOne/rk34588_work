#pragma once

#include <QWidget>
#include <string>

class QButtonGroup;
class QComboBox;
class QDateTimeEdit;
class QLabel;
class QPushButton;
class PlaybackController;
class TimelineBar;
class VideoWidget;

// 回放窗口（竖屏 1080×1920）：上面画面，下面时间、时间轴、提示、按钮
class PlaybackWindow : public QWidget {
    Q_OBJECT

public:
    PlaybackWindow(const std::string &databaseFilePath, int channelIndex, qint64 startTimeMs,
                   QWidget *parent = nullptr);

    void runDemoSequence(); // N4_UI_DEMO=1：按固定顺序点一遍（录演示、上板自测用），日志里打印每一步

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void buildLayout();
    void connectSignals();
    void switchChannel(int channelIndex, qint64 startTimeMs);
    void showStatus(const QString &statusText, bool isWarning, int durationMs);
    void setRateFromButton(double rate);
    void setPausedFromButton(bool shouldPause);
    void refreshTimeLabel();

    PlaybackController *controller = nullptr;
    VideoWidget *videoWidget = nullptr;
    QLabel *timeLabel = nullptr;
    TimelineBar *timelineBar = nullptr;
    QLabel *statusLabel = nullptr;
    QComboBox *channelComboBox = nullptr;
    QPushButton *playPauseButton = nullptr;
    QPushButton *exitButton = nullptr;
    QButtonGroup *rateButtonGroup = nullptr;
    QDateTimeEdit *jumpTimeEdit = nullptr;
    QPushButton *jumpButton = nullptr;
    bool isPaused = false;
    double currentRate = 1.0;
    qint64 lastFrameTimeMs = -1;
    int statusSerial = 0; // 新提示盖掉旧提示时，旧提示的定时清除不要清掉新的
    bool isWarningShowing = false; // 红色警告还在显示：新提示接在后面，不盖掉它
};
