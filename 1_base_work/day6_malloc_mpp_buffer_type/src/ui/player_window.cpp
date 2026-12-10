#include "ui/player_window.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "ui/buffer_mode_dialog.h"
#include "ui/video_file_dialog.h"

/**
 * @brief 构造
 * @param[in] parent  父控件
 * @note 第 1 步 建控件；第 2 步 排布局；第 3 步 连信号和槽；第 4 步 启动刷新进度的定时器。
 *       PlayerController 不在这里建：openFile 时按内存配置建，换配置时删掉重建
 */
PlayerWindow::PlayerWindow(QWidget *parent) : QWidget(parent) {
    // 第 1 步 建控件。new 的时候传 this 当父对象：窗口析构时 Qt 自动 delete 它们，不用手动释放
    videoWidget = new VideoWidget(this);
    statsLabel = new QLabel(this);
    bufferModeButton = new QPushButton(this);
    videoFileButton = new QPushButton(QStringLiteral("选择视频"), this);
    playPauseButton = new QPushButton(QStringLiteral("暂停"), this);
    positionSlider = new TouchSeekSlider(this); // 横向进度条，按哪里跳哪里（见 touch_seek_slider.h）
    timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    exitButton = new QPushButton(QStringLiteral("退出"), this);
    statusLabel = new QLabel(this);
    progressTimer = new QTimer(this);

    // 触摸屏上手指点按钮：按钮做高一点、字大一点。
    // 文字颜色、背景色要写明：窗口的样式表 background-color: black 会传给所有子控件，按钮背景也变成黑的，
    // 而按钮文字默认是黑色 → 黑底黑字，只看得见边框（2026-11-19 上板截图发现）。
    // 字设成白色，背景用深灰 #333333 和窗口的黑色区分开；按下时（:pressed）变成更浅的灰，手指按下去有反馈。
    // padding: 0 24px：文字左右各留 24px（上下 0），不然「内存配置：半内部分配」的字贴着边框（2026-12-10 上板截图）
    const QString buttonStyle = QStringLiteral(
            "QPushButton { font-size: 36px; min-height: 96px; min-width: 160px; padding: 0 24px; color: white;"
            " background-color: #333333; border: 2px solid #888888; border-radius: 12px; }"
            "QPushButton:pressed { background-color: #555555; }");
    playPauseButton->setStyleSheet(buttonStyle);
    exitButton->setStyleSheet(buttonStyle);
    bufferModeButton->setStyleSheet(buttonStyle);
    videoFileButton->setStyleSheet(buttonStyle);
    timeLabel->setStyleSheet(QStringLiteral("font-size: 32px; color: white;"));
    // 统计用等宽字体（monospace），几行数字上下对得齐
    statsLabel->setStyleSheet(QStringLiteral("font-size: 26px; color: #7FD67F; font-family: monospace;"));
    statsLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QStringLiteral("font-size: 28px; color: #E8A908;"));
    // 进度条的滑块也做大：groove 是轨道，handle 是滑块
    positionSlider->setStyleSheet(QStringLiteral(
            "QSlider::groove:horizontal { height: 16px; background: #555555; border-radius: 8px; }"
            "QSlider::sub-page:horizontal { background: #0E83E3; border-radius: 8px; }"
            "QSlider::handle:horizontal { width: 56px; margin: -20px 0; background: white; border-radius: 28px; }"));
    positionSlider->setMinimumHeight(96);
    setStyleSheet(QStringLiteral("background-color: black;"));

    // 第 2 步 布局：竖着排（最上面一排是统计和两个按钮；中间是画面，占掉所有多余空间；控制条、状态栏在下）
    auto *topButtonLayout = new QVBoxLayout; // 右上角两个按钮，竖着排：内存配置在上，选择视频在下
    topButtonLayout->addWidget(bufferModeButton);
    topButtonLayout->addWidget(videoFileButton);
    topButtonLayout->addStretch(1); // 统计文字比两个按钮高时，多出来的高度放在按钮下面，按钮贴着顶

    auto *topLayout = new QHBoxLayout; // 统计（左，占满多余宽度）+ 两个按钮（右上角）
    topLayout->setContentsMargins(16, 16, 16, 0);
    topLayout->addWidget(statsLabel, 1, Qt::AlignTop);
    topLayout->addLayout(topButtonLayout);

    auto *controlLayout = new QHBoxLayout; // 一排控制按钮，横着排
    controlLayout->addWidget(playPauseButton);
    controlLayout->addWidget(positionSlider, 1); // 第二个参数 1 = 伸展系数：多余的宽度都给进度条
    controlLayout->addWidget(timeLabel);
    controlLayout->addWidget(exitButton);

    auto *mainLayout = new QVBoxLayout(this); // 传 this：这个布局管理整个窗口
    mainLayout->setContentsMargins(0, 0, 0, 16);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(videoWidget, 1); // 伸展系数 1：多余的高度都给画面
    mainLayout->addLayout(controlLayout);
    mainLayout->addWidget(statusLabel);

    // 第 3 步 连信号和槽：connect(发送者, 信号, 接收者, 槽)。
    // PlayerController 的信号在 createPlayerController 里连（它会被删掉重建）
    // 画面区域大小变了 → 告诉 controller，RGA 按新大小缩放（接收者是 lambda，直接写）
    connect(videoWidget, &VideoWidget::sizeChanged, this, [this](int width, int height) {
        if (playerController) {
            playerController->setVideoBoxSize(width, height);
        }
    });
    connect(bufferModeButton, &QPushButton::clicked, this, &PlayerWindow::handleBufferModeClicked);
    connect(videoFileButton, &QPushButton::clicked, this, &PlayerWindow::handleVideoFileClicked);
    connect(playPauseButton, &QPushButton::clicked, this, &PlayerWindow::handlePlayPauseClicked);
    connect(positionSlider, &QSlider::sliderReleased, this, &PlayerWindow::handleSliderReleased);
    connect(positionSlider, &QSlider::sliderMoved, this, &PlayerWindow::handleSliderMoved);
    // sliderPressed：按下的那一刻（TouchSeekSlider 已经把滑块挪到手指下了）就 seek 一次，点一下也能跳过去
    connect(positionSlider, &QSlider::sliderPressed, this, [this]() {
        dragSeekTimer.start();
        playerController->seekTo(static_cast<int64_t>(positionSlider->sliderPosition()) * 1000);
    });
    connect(positionSlider, &QSlider::actionTriggered, this, &PlayerWindow::handleSliderAction);
    // 退出：QApplication::quit 让 main 里的 app.exec() 返回
    connect(exitButton, &QPushButton::clicked, qApp, &QApplication::quit);
    connect(progressTimer, &QTimer::timeout, this, &PlayerWindow::refreshProgress);

    // 第 4 步 每 200 ms 刷新一次进度
    progressTimer->start(200);
}

/**
 * @brief 析构
 * @return 无
 * @note 先停线程，再让 Qt 删子控件
 */
PlayerWindow::~PlayerWindow() { stopPlayback(); }

/**
 * @brief 停止播放
 * @return 无
 * @note 交给 PlayerController::stop()，它可以重复调用（析构时还会再调一次，不会出问题）
 */
void PlayerWindow::stopPlayback() {
    if (playerController) {
        playerController->stop();
    }
}

/**
 * @brief 打开文件
 * @param[in] filePath         路径
 * @param[in] shouldPlayAudio  要不要声音
 * @param[in] bufferModeKind       初始内存配置
 * @return true = 成功；false = 失败
 * @note 进度条单位是毫秒（QSlider 只能用 int，微秒会超出 int 的范围：int 最大约 2147 秒）
 */
bool PlayerWindow::openFile(const QString &filePath, bool shouldPlayAudio, FrameBufferModeKind bufferModeKind) {
    openedFilePath = filePath;
    isAudioEnabled = shouldPlayAudio;
    currentBufferModeKind = bufferModeKind;
    bufferModeButton->setText(QStringLiteral("内存配置：%1").arg(QString::fromUtf8(getFrameBufferModeTitle(bufferModeKind))));
    createPlayerController();

    QString errorMessage;
    if (!playerController->openFile(filePath, shouldPlayAudio, bufferModeKind, 0, errorMessage)) {
        statusLabel->setText(errorMessage);
        playPauseButton->setEnabled(false);
        bufferModeButton->setEnabled(false);
        return false;
    }
    const int durationMs = static_cast<int>(playerController->getDurationUs() / 1000);
    positionSlider->setRange(0, durationMs);
    positionSlider->setPageStep(10 * 1000); // 点进度条空白处一次跳 10 秒
    statusLabel->setText(filePath + (shouldPlayAudio ? QString() : QStringLiteral("（不播声音）")));
    return true;
}

/**
 * @brief 新建 PlayerController
 * @return 无
 * @note 第 1 步 new（传 this 当父对象，窗口析构时 Qt 兜底删掉）；第 2 步 连信号；第 3 步 告诉它画面区域多大
 */
void PlayerWindow::createPlayerController() {
    // 第 1 步
    playerController = new PlayerController(this);
    // 第 2 步 画面：controller 发 videoPictureReady → videoWidget 显示
    connect(playerController, &PlayerController::videoPictureReady, videoWidget, &VideoWidget::showPicture);
    connect(playerController, &PlayerController::playbackFinished, this, &PlayerWindow::handlePlaybackFinished);
    connect(playerController, &PlayerController::errorOccurred, this, &PlayerWindow::handlePlayerError);
    // 第 3 步 sizeChanged 只在大小变化时发；新建的 controller 不知道现在多大，主动告诉它一次
    playerController->setVideoBoxSize(videoWidget->width(), videoWidget->height());
}

/**
 * @brief 点了「内存配置」
 * @return 无
 * @note exec()：弹出模态弹窗，在这里"卡住"（内部跑一个事件循环，界面照常刷新），关掉弹窗才返回
 */
void PlayerWindow::handleBufferModeClicked() {
    BufferModeDialog dialog(currentBufferModeKind, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const FrameBufferModeKind selectedModeKind = dialog.getSelectedModeKind();
    if (selectedModeKind == currentBufferModeKind) {
        return; // 没换，不用重来
    }
    restartWithBufferMode(selectedModeKind);
}

/**
 * @brief 换内存配置重新开始
 * @param[in] newBufferModeKind  新配置
 * @return 无
 * @note 第 1 步 记下位置和暂停状态；第 2 步 delete 旧 controller：析构里 stop() 等三个线程退出，
 *       视频线程里的 MppVideoDecoder 随之析构（mpp_destroy → 放掉组 → 关掉外部 fd）；
 *       第 3 步 新建 controller，用新配置从原位置打开；第 4 步 原来是暂停的就接着暂停
 */
void PlayerWindow::restartWithBufferMode(FrameBufferModeKind newBufferModeKind) {
    // 第 1 步 播完了就从头开始；否则接着现在的位置
    const int64_t resumePositionUs = isPlaybackFinished ? 0 : playerController->getPositionUs();
    const bool wasPaused = playerController->isPaused();

    // 第 2 步 delete：同步等线程退出，最多几十毫秒（视频线程每 10 ms 看一次 shouldStop）。
    //   已经排进事件队列、还没执行的 "显示这一帧" 调用，接收对象（controller）删掉后 Qt 会自动丢弃，不会访问野指针
    delete playerController;
    playerController = nullptr;

    // 第 3 步 新配置
    currentBufferModeKind = newBufferModeKind;
    bufferModeButton->setText(
            QStringLiteral("内存配置：%1").arg(QString::fromUtf8(getFrameBufferModeTitle(newBufferModeKind))));
    createPlayerController();
    QString errorMessage;
    if (!playerController->openFile(openedFilePath, isAudioEnabled, newBufferModeKind, resumePositionUs, errorMessage)) {
        statusLabel->setText(errorMessage);
        return;
    }
    isPlaybackFinished = false;
    statusLabel->setText(QStringLiteral("已换成「%1」，从 %2 接着播")
                                 .arg(QString::fromUtf8(getFrameBufferModeTitle(newBufferModeKind)),
                                      formatTime(resumePositionUs)));

    // 第 4 步 暂停状态保持不变
    playerController->setPaused(wasPaused);
    playPauseButton->setText(wasPaused ? QStringLiteral("播放") : QStringLiteral("暂停"));
}

/**
 * @brief 点了「选择视频」
 * @return 无
 * @note exec()：弹出模态弹窗，关掉才返回。点「取消」或选的就是正在播的文件：什么都不做
 */
void PlayerWindow::handleVideoFileClicked() {
    VideoFileDialog dialog(openedFilePath, this);
    if (dialog.exec() != QDialog::Accepted) {
        return; // 取消：弹窗已经关掉，接着播原来的
    }
    const QString selectedFilePath = dialog.getSelectedFilePath();
    if (selectedFilePath.isEmpty() || selectedFilePath == openedFilePath) {
        return; // 没选，或者没换
    }
    restartWithVideoFile(selectedFilePath);
}

/**
 * @brief 换一个视频文件从头播放
 * @param[in] newFilePath  新文件的完整路径
 * @return 无
 * @note 第 1 步 delete 旧 controller（和 restartWithBufferMode 第 2 步一样：停线程、销毁解码器）；
 *       第 2 步 新建 controller，用现在的内存配置从 0 打开新文件；第 3 步 进度条换成新文件的总长，按钮回到"暂停"
 */
void PlayerWindow::restartWithVideoFile(const QString &newFilePath) {
    // 第 1 步
    delete playerController;
    playerController = nullptr;

    // 第 2 步 内存配置、要不要声音都保持不变
    createPlayerController();
    QString errorMessage;
    if (!playerController->openFile(newFilePath, isAudioEnabled, currentBufferModeKind, 0, errorMessage)) {
        statusLabel->setText(errorMessage);
        return;
    }
    openedFilePath = newFilePath; // 之后换内存配置时重新打开的是这个新文件

    // 第 3 步
    isPlaybackFinished = false;
    const int durationMs = static_cast<int>(playerController->getDurationUs() / 1000);
    positionSlider->setRange(0, durationMs);
    positionSlider->setValue(0);
    playPauseButton->setText(QStringLiteral("暂停"));
    statusLabel->setText(newFilePath + (isAudioEnabled ? QString() : QStringLiteral("（不播声音）")));
}

/**
 * @brief 刷新内存统计
 * @return 无
 * @note 字节换成 MB（÷ 1024 ÷ 1024）显示；number(数, 'f', 1)：保留 1 位小数
 */
void PlayerWindow::refreshFrameBufferStats() {
    FrameBufferStats stats;
    if (!playerController || !playerController->getFrameBufferStats(stats)) {
        statsLabel->setText(QStringLiteral("没有视频流"));
        return;
    }
    // lambda：字节 → "12.3 MB"
    auto formatMegabytes = [](double sizeBytes) {
        return QString::number(sizeBytes / 1024.0 / 1024.0, 'f', 1) + QStringLiteral(" MB");
    };
    QString text;
    text += QStringLiteral("内存来源：%1\n").arg(QString::fromStdString(stats.allocatorName));
    text += QStringLiteral("画面 %1x%2，每帧 buffer %3，info change %4 次\n")
                    .arg(stats.frameWidth)
                    .arg(stats.frameHeight)
                    .arg(formatMegabytes(static_cast<double>(stats.frameBufferSizeBytes)))
                    .arg(stats.infoChangeCount);
    if (stats.modeKind == FrameBufferModeKind::PureInternal) {
        text += QStringLiteral("交给解码器的组：没有（解码器自己建，看不到）\n");
    } else {
        // mpp_buffer_group_unused 对两种组算法不同（rk_code/external/mpp/mpp/base/mpp_buffer.cpp 第 394～400 行）：
        //   内部组（半内部配置）返回 上限 − 正在用的块数，可能比组里现有的块数还大（实测 9 块时返回 20），
        //   所以写成"离上限还差"；外部组返回的才是真正空闲的块数
        const bool isInternalGroup = stats.modeKind == FrameBufferModeKind::HalfInternal;
        const QString unusedText = isInternalGroup ? QStringLiteral("离上限还差 %1 块") : QStringLiteral("空闲 %1 块");
        text += QStringLiteral("交给解码器的组：%1 块（上限 %2），%3，共 %4\n")
                        .arg(stats.groupBufferCount)
                        .arg(stats.groupLimitCount)
                        .arg(unusedText.arg(stats.groupUnusedCount))
                        .arg(formatMegabytes(static_cast<double>(stats.groupUsageBytes)));
    }
    text += QStringLiteral("输出帧见过的不同 buffer：%1 块（已输出 %2 帧）\n")
                    .arg(stats.distinctOutputBufferCount)
                    .arg(stats.outputFrameCount);
    text += QStringLiteral("我们自己分配：%1\n").arg(formatMegabytes(static_cast<double>(stats.externalAllocatedBytes)));
    // 程序启动以来累计分配过多少，只加不减（MPP 的计数 bug，见 mpp_video_decoder.cpp 第 3 步）：
    // 换配置、换文件时旧解码器的内存已经放掉了，这个数还会接着往上加，不代表泄漏
    text += QStringLiteral("MPP 内部组累计分配（外部 commit 的不算，只加不减）：%1")
                    .arg(formatMegabytes(stats.mppInternalAllocatedSinceStartBytes));
    statsLabel->setText(text);
}

/**
 * @brief 播放/暂停 按钮
 * @return 无
 * @note 播完了：seek 到开头并继续播放
 */
void PlayerWindow::handlePlayPauseClicked() {
    if (isPlaybackFinished) {
        isPlaybackFinished = false;
        playerController->seekTo(0);
        playerController->setPaused(false);
        playPauseButton->setText(QStringLiteral("暂停"));
        return;
    }
    const bool shouldPause = !playerController->isPaused();
    playerController->setPaused(shouldPause);
    playPauseButton->setText(shouldPause ? QStringLiteral("播放") : QStringLiteral("暂停"));
}

/**
 * @brief 松开进度条
 * @return 无
 * @note 拖动以后可能已经不在结尾了，清掉"播完了"的状态
 */
void PlayerWindow::handleSliderReleased() {
    isPlaybackFinished = false;
    playPauseButton->setText(playerController->isPaused() ? QStringLiteral("播放") : QStringLiteral("暂停"));
    playerController->seekTo(static_cast<int64_t>(positionSlider->sliderPosition()) * 1000);
}

/**
 * @brief 拖动中：时间文字跟着手指，隔一段时间 seek 一次
 * @param[in] positionMs  滑块位置，毫秒
 * @return 无
 * @note QElapsedTimer::elapsed()：从上次 start() 到现在过了多少毫秒；restart() 返回同样的值并重新计时
 */
void PlayerWindow::handleSliderMoved(int positionMs) {
    const int64_t positionUs = static_cast<int64_t>(positionMs) * 1000;
    timeLabel->setText(formatTime(positionUs) + QStringLiteral(" / ") + formatTime(playerController->getDurationUs()));
    if (dragSeekTimer.elapsed() >= kDragSeekIntervalMs) {
        dragSeekTimer.restart();
        playerController->seekTo(positionUs);
    }
}

/**
 * @brief 进度条翻页
 * @param[in] action  动作类型
 * @return 无
 * @note 拖动（SliderMove）在松手时统一处理，这里只管翻页
 */
void PlayerWindow::handleSliderAction(int action) {
    if (action == QAbstractSlider::SliderPageStepAdd || action == QAbstractSlider::SliderPageStepSub) {
        handleSliderReleased();
    }
}

/**
 * @brief 刷新进度
 * @return 无
 * @note isSliderDown()：手指正按着滑块
 */
void PlayerWindow::refreshProgress() {
    if (!playerController) {
        return; // 还没打开文件
    }
    refreshFrameBufferStats();
    if (positionSlider->isSliderDown()) {
        return; // 手指按着：进度条和时间文字都由 handleSliderMoved 跟着手指更新，这里不抢
    }
    const int64_t positionUs = playerController->getPositionUs();
    positionSlider->setValue(static_cast<int>(positionUs / 1000));
    timeLabel->setText(formatTime(positionUs) + QStringLiteral(" / ") + formatTime(playerController->getDurationUs()));
}

/**
 * @brief 播完了
 * @return 无
 * @note 可能收到两次，重复设置没关系
 */
void PlayerWindow::handlePlaybackFinished() {
    isPlaybackFinished = true;
    playPauseButton->setText(QStringLiteral("重播"));
    statusLabel->setText(QStringLiteral("播放结束"));
}

/**
 * @brief 显示错误
 * @param[in] message  说明
 * @return 无
 * @note 只显示最近一条
 */
void PlayerWindow::handlePlayerError(const QString &message) { statusLabel->setText(message); }

/**
 * @brief 微秒 → "分:秒"
 * @param[in] timeUs  微秒
 * @return 文字
 * @note arg(数, 宽度, 进制, 填充字符)：宽度 2、不够补 '0'，5 → "05"
 */
QString PlayerWindow::formatTime(int64_t timeUs) {
    const int64_t totalSeconds = timeUs / 1000000;
    return QStringLiteral("%1:%2")
            .arg(totalSeconds / 60, 2, 10, QLatin1Char('0'))
            .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'));
}
