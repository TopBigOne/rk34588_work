#include "ui/playback_window.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <iterator>
#include <vector>

#include "common/log.h"
#include "ui/playback_controller.h"
#include "ui/timeline_bar.h"
#include "ui/video_widget.h"

static const char *const kTag = "PlaybackWindow";
static const double kRates[] = {1.0, 2.0, 4.0, 8.0, 16.0};

PlaybackWindow::PlaybackWindow(const std::string &databaseFilePath, int channelIndex, qint64 startTimeMs,
                               QWidget *parent)
    : QWidget(parent) {
    controller = new PlaybackController(databaseFilePath, this); // 父对象是窗口：窗口析构时一起析构（先停回放线程）
    buildLayout();
    connectSignals();
    for (const int existingChannelIndex : controller->listChannels()) {
        channelComboBox->addItem(QString("通道 %1").arg(existingChannelIndex), existingChannelIndex);
    }
    const int comboIndex = channelComboBox->findData(channelIndex);
    channelComboBox->setCurrentIndex(comboIndex >= 0 ? comboIndex : 0);
    if (channelComboBox->count() == 0) {
        showStatus("索引里没有录像", true, 0);
        return;
    }
    switchChannel(channelComboBox->currentData().toInt(), startTimeMs);
}

void PlaybackWindow::buildLayout() {
    setStyleSheet("QWidget { background: #1e1e1e; color: white; font-size: 30px; }"
                  "QPushButton { background: #3a3a3a; border: 2px solid #555; border-radius: 10px; min-height: 90px; }"
                  "QPushButton:checked { background: #2e7d4f; }"
                  "QComboBox, QDateTimeEdit { min-height: 80px; background: #2a2a2a; }");
    videoWidget = new VideoWidget(this);
    timeLabel = new QLabel("--", this);
    timeLabel->setAlignment(Qt::AlignCenter);
    timeLabel->setStyleSheet("font-size: 40px;");
    timelineBar = new TimelineBar(this);
    statusLabel = new QLabel(this);
    statusLabel->setAlignment(Qt::AlignCenter);
    statusLabel->setWordWrap(true);
    statusLabel->setMinimumHeight(100);

    channelComboBox = new QComboBox(this);
    playPauseButton = new QPushButton("暂停", this);
    exitButton = new QPushButton("退出", this);
    QHBoxLayout *controlRowLayout = new QHBoxLayout;
    controlRowLayout->addWidget(channelComboBox, 2);
    controlRowLayout->addWidget(playPauseButton, 1);
    controlRowLayout->addWidget(exitButton, 1);

    rateButtonGroup = new QButtonGroup(this);
    rateButtonGroup->setExclusive(true);
    QHBoxLayout *rateRowLayout = new QHBoxLayout;
    for (int rateIndex = 0; rateIndex < static_cast<int>(std::size(kRates)); rateIndex++) {
        QPushButton *rateButton = new QPushButton(QString("%1×").arg(kRates[rateIndex]), this);
        rateButton->setCheckable(true);
        rateButton->setChecked(rateIndex == 0);
        rateButtonGroup->addButton(rateButton, rateIndex);
        rateRowLayout->addWidget(rateButton);
    }

    jumpTimeEdit = new QDateTimeEdit(this);
    jumpTimeEdit->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
    jumpButton = new QPushButton("跳转", this);
    QHBoxLayout *jumpRowLayout = new QHBoxLayout;
    jumpRowLayout->addWidget(jumpTimeEdit, 3);
    jumpRowLayout->addWidget(jumpButton, 1);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 20);
    mainLayout->addWidget(videoWidget);
    mainLayout->addWidget(timeLabel);
    mainLayout->addWidget(timelineBar);
    mainLayout->addWidget(statusLabel);
    mainLayout->addStretch(1);
    mainLayout->addLayout(controlRowLayout);
    mainLayout->addLayout(rateRowLayout);
    mainLayout->addLayout(jumpRowLayout);
}

void PlaybackWindow::connectSignals() {
    connect(controller, &PlaybackController::pictureReady, this, [this](const QImage &picture, qint64 frameTimeMs) {
        videoWidget->showPicture(picture);
        timelineBar->setPositionMs(frameTimeMs);
        lastFrameTimeMs = frameTimeMs;
        refreshTimeLabel();
    });
    connect(controller, &PlaybackController::gapSkipped, this, [this](qint64 gapStartMs, qint64 gapEndMs) {
        showStatus(QString("这段没有录像：%1 → %2，跳过 %3 秒")
                           .arg(QDateTime::fromMSecsSinceEpoch(gapStartMs).toString("HH:mm:ss"))
                           .arg(QDateTime::fromMSecsSinceEpoch(gapEndMs).toString("HH:mm:ss"))
                           .arg((gapEndMs - gapStartMs) / 1000.0, 0, 'f', 1),
                   false, 2000);
    });
    connect(controller, &PlaybackController::playbackEnded, this, [this] { showStatus("播完了（后面没有录像）", false, 0); });
    connect(controller, &PlaybackController::warningRaised, this,
            [this](const QString &warningText) { showStatus(warningText, true, 3000); });
    connect(videoWidget, &VideoWidget::sizeChanged, controller, &PlaybackController::setOutputSize);

    connect(timelineBar, &TimelineBar::previewRequested, controller, &PlaybackController::previewAt);
    connect(timelineBar, &TimelineBar::seekRequested, controller, &PlaybackController::seekTo);

    connect(playPauseButton, &QPushButton::clicked, this, [this] { setPausedFromButton(!isPaused); });
    connect(exitButton, &QPushButton::clicked, this, &QWidget::close);
    connect(rateButtonGroup, &QButtonGroup::idClicked, this,
            [this](int rateIndex) { setRateFromButton(kRates[rateIndex]); });
    connect(channelComboBox, QOverload<int>::of(&QComboBox::activated), this,
            [this](int comboIndex) { switchChannel(channelComboBox->itemData(comboIndex).toInt(), -1); });
    connect(jumpButton, &QPushButton::clicked, this,
            [this] { controller->seekTo(jumpTimeEdit->dateTime().toMSecsSinceEpoch()); });
}

void PlaybackWindow::switchChannel(int channelIndex, qint64 startTimeMs) {
    if (!controller->openChannel(channelIndex) || controller->getTimeline() == nullptr ||
        controller->getTimeline()->isEmpty()) {
        showStatus(QString("通道 %1 没有录像").arg(channelIndex), true, 0);
        return;
    }
    std::vector<std::pair<qint64, qint64>> segmentRanges;
    for (const RecordingSegment &segment : controller->getTimeline()->getSegments()) {
        segmentRanges.emplace_back(segment.startTimeMs, segment.endTimeMs);
    }
    timelineBar->setSegmentRanges(segmentRanges);
    const qint64 firstStartMs = segmentRanges.front().first;
    const qint64 seekTimeMs = startTimeMs >= 0 ? startTimeMs : firstStartMs;
    jumpTimeEdit->setDateTime(QDateTime::fromMSecsSinceEpoch(seekTimeMs));
    // 新的回放线程倍速是 1×、没暂停：按钮状态跟着复位
    currentRate = 1.0;
    rateButtonGroup->button(0)->setChecked(true);
    isPaused = false;
    playPauseButton->setText("暂停");
    controller->seekTo(seekTimeMs);
    LOGI(kTag, "通道 %d：%zu 段，从 %lld 开始播", channelIndex, segmentRanges.size(), static_cast<long long>(seekTimeMs));
}

void PlaybackWindow::refreshTimeLabel() {
    if (lastFrameTimeMs < 0) {
        return;
    }
    timeLabel->setText(QString("%1   %2×%3")
                               .arg(QDateTime::fromMSecsSinceEpoch(lastFrameTimeMs).toString("yyyy-MM-dd HH:mm:ss.zzz"))
                               .arg(currentRate)
                               .arg(isPaused ? "  已暂停" : ""));
}

void PlaybackWindow::setRateFromButton(double rate) {
    currentRate = rate;
    controller->setRate(rate);
    rateButtonGroup->button(static_cast<int>(std::find(std::begin(kRates), std::end(kRates), rate) - std::begin(kRates)))
            ->setChecked(true);
}

void PlaybackWindow::setPausedFromButton(bool shouldPause) {
    isPaused = shouldPause;
    playPauseButton->setText(isPaused ? "播放" : "暂停");
    controller->setPaused(isPaused);
    refreshTimeLabel();
}

void PlaybackWindow::showStatus(const QString &statusText, bool isWarning, int durationMs) {
    // 故障注入时“文件坏了 → 跳过 → 空档”几条提示前后只差零点几秒（上板实测），后来的不能把警告盖掉
    QString shownText = statusText;
    if (isWarningShowing) {
        shownText = statusLabel->text() + "\n" + statusText;
        isWarning = true;
        durationMs = durationMs > 0 ? std::max(durationMs, 3000) : 0;
    }
    isWarningShowing = isWarning;
    statusLabel->setStyleSheet(isWarning ? "color: #ff6b5b;" : "color: #f0c040;");
    statusLabel->setText(shownText);
    const int mySerial = ++statusSerial;
    if (durationMs > 0) {
        QTimer::singleShot(durationMs, this, [this, mySerial] {
            if (mySerial == statusSerial) {
                statusLabel->clear();
                isWarningShowing = false;
            }
        });
    }
}

void PlaybackWindow::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    videoWidget->setFixedHeight(width() * 9 / 16); // 16:9 画面占满宽度；竖屏下面的地方放控件
}

// 演示顺序：1× 播 4 秒 → 4× 4 秒 → 16× 4 秒 → 1× → 暂停 2 秒 → 继续 → 拖动预览 3 个点 → 松手 → 跳到空档里 → 退出
void PlaybackWindow::runDemoSequence() {
    const RecordingTimeline *timeline = controller->getTimeline();
    if (timeline == nullptr || timeline->isEmpty()) {
        return;
    }
    const auto &segments = timeline->getSegments();
    const qint64 firstStartMs = segments.front().startTimeMs;
    const qint64 lastEndMs = segments.back().endTimeMs;
    const auto gaps = timeline->listGaps();
    const qint64 time20PercentMs = firstStartMs + (lastEndMs - firstStartMs) / 5;
    const qint64 time50PercentMs = firstStartMs + (lastEndMs - firstStartMs) / 2;
    const qint64 time70PercentMs = firstStartMs + (lastEndMs - firstStartMs) * 7 / 10;
    const qint64 inGapTimeMs = gaps.empty() ? firstStartMs : (gaps[0].first + gaps[0].second) / 2;
    struct DemoStep {
        int atMs;
        const char *name;
        std::function<void()> action;
    };
    const std::vector<DemoStep> demoSteps = {
            {4000, "4×", [this] { setRateFromButton(4.0); }},
            {8000, "16×（只解 I 帧）", [this] { setRateFromButton(16.0); }},
            {12000, "1×", [this] { setRateFromButton(1.0); }},
            {14000, "暂停", [this] { setPausedFromButton(true); }},
            {16000, "继续", [this] { setPausedFromButton(false); }},
            {18000, "拖动预览 20%", [this, time20PercentMs] { controller->previewAt(time20PercentMs); }},
            {18300, "拖动预览 50%", [this, time50PercentMs] { controller->previewAt(time50PercentMs); }},
            {18600, "拖动预览 70%", [this, time70PercentMs] { controller->previewAt(time70PercentMs); }},
            {19000, "松手：精确 seek 70%", [this, time70PercentMs] { controller->seekTo(time70PercentMs); }},
            {22000, "跳到空档里", [this, inGapTimeMs] { controller->seekTo(inGapTimeMs); }},
            {26000, "退出", [this] { close(); }},
    };
    for (const DemoStep &demoStep : demoSteps) {
        // PreciseTimer：2 秒以上的 singleShot 默认是粗精度定时器，会对齐到整秒，几个步骤挤在一起触发（上板实测）
        QTimer::singleShot(demoStep.atMs, Qt::PreciseTimer, this, [demoStep] {
            LOGI(kTag, "演示：%s", demoStep.name);
            demoStep.action();
        });
    }
}
