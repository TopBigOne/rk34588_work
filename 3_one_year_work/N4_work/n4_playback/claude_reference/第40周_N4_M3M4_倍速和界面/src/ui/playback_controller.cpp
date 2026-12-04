#include "ui/playback_controller.h"

#include <algorithm>
#include <set>

#include "app/app_config.h"
#include "common/log.h"
#include "video/rga_color_converter.h"

static const char *const kTag = "PlaybackController";

PlaybackController::PlaybackController(std::string requestedDatabaseFilePath, QObject *parent)
    : QObject(parent), databaseFilePath(std::move(requestedDatabaseFilePath)) {
    if (!recordIndex.open(databaseFilePath)) {
        LOGE(kTag, "索引打不开：%s", databaseFilePath.c_str());
    }
}

PlaybackController::~PlaybackController() { stopPlaybackThread(); }

void PlaybackController::stopPlaybackThread() {
    if (enginePtr) {
        enginePtr->stop();
    }
    if (playbackThread.joinable()) {
        playbackThread.join();
    }
    enginePtr.reset();
}

std::vector<int> PlaybackController::listChannels() const {
    std::set<int> channelSet;
    for (const RecordingEntry &entry : recordIndex.listAllRecordings()) {
        channelSet.insert(entry.channelIndex);
    }
    return std::vector<int>(channelSet.begin(), channelSet.end());
}

bool PlaybackController::openChannel(int channelIndex) {
    stopPlaybackThread();
    PlaybackEngineConfig engineConfig;
    engineConfig.maxPresentFps = kMaxPresentFps;
    engineConfig.keyFrameOnlyRateThreshold = kKeyFrameOnlyRateThreshold;
    auto newEnginePtr = std::make_unique<PlaybackEngine>(engineConfig);
    const bool isOpened = newEnginePtr->open(recordIndex, channelIndex, [this](MppFrame decodedFrame, int64_t frameTimeMs) {
        handleFrameFromEngine(decodedFrame, frameTimeMs);
    });
    if (!isOpened) {
        return false;
    }
    // 下面三个回调都在回放线程里调用：排进 UI 线程再发信号
    newEnginePtr->setGapCallback([this](int64_t gapStartMs, int64_t gapEndMs) {
        QMetaObject::invokeMethod(
                this, [this, gapStartMs, gapEndMs] { emit gapSkipped(gapStartMs, gapEndMs); }, Qt::QueuedConnection);
    });
    newEnginePtr->setEndCallback([this] {
        QMetaObject::invokeMethod(this, [this] { emit playbackEnded(); }, Qt::QueuedConnection);
    });
    newEnginePtr->setWarningCallback([this](const std::string &warningText) {
        const QString warningQText = QString::fromStdString(warningText);
        QMetaObject::invokeMethod(this, [this, warningQText] { emit warningRaised(warningQText); }, Qt::QueuedConnection);
    });
    enginePtr = std::move(newEnginePtr);
    PlaybackEngine *engine = enginePtr.get();
    playbackThread = std::thread([engine] { engine->runPlaybackLoop(); });
    return true;
}

void PlaybackController::seekTo(qint64 timeMs) {
    if (enginePtr) {
        enginePtr->requestSeek(timeMs);
    }
}

void PlaybackController::previewAt(qint64 timeMs) {
    if (enginePtr) {
        enginePtr->requestPreviewSeek(timeMs);
    }
}

void PlaybackController::setRate(double rate) {
    if (enginePtr) {
        enginePtr->requestRate(rate);
    }
}

void PlaybackController::setPaused(bool shouldPause) {
    if (enginePtr) {
        enginePtr->requestPause(shouldPause);
    }
}

void PlaybackController::setOutputSize(int widgetWidth, int widgetHeight) {
    outputAreaWidth.store(widgetWidth);
    outputAreaHeight.store(widgetHeight);
}

void PlaybackController::handleFrameFromEngine(MppFrame decodedFrame, int64_t frameTimeMs) {
    // 第 1 步 界面积压了就不转了（fetch_add 返回加之前的值）
    if (pendingPictureCount.fetch_add(1) >= kMaxPendingPictureCount) {
        pendingPictureCount.fetch_sub(1);
        return;
    }

    // 第 2 步 按画面比例放进显示区域：宽对齐到 16（RGA 输出 RGBX 的要求），高取偶数
    const int frameWidth = static_cast<int>(mpp_frame_get_width(decodedFrame));
    const int frameHeight = static_cast<int>(mpp_frame_get_height(decodedFrame));
    const int areaWidth = std::max(16, outputAreaWidth.load());
    const int areaHeight = std::max(2, outputAreaHeight.load());
    int pictureWidth = areaWidth;
    int pictureHeight = static_cast<int>(static_cast<int64_t>(areaWidth) * frameHeight / frameWidth);
    if (pictureHeight > areaHeight) {
        pictureHeight = areaHeight;
        pictureWidth = static_cast<int>(static_cast<int64_t>(areaHeight) * frameWidth / frameHeight);
    }
    pictureWidth = std::max(16, pictureWidth & ~15);
    pictureHeight = std::max(2, pictureHeight & ~1);
    RgbxPicture picture;
    if (!convertNv12FrameToRgbxByRga(decodedFrame, pictureWidth, pictureHeight, picture)) {
        pendingPictureCount.fetch_sub(1);
        return;
    }

    // 第 3 步 包成 QImage（不复制像素，来源：Day 8 player_controller.cpp handlePictureFromWorker），排进 UI 线程
    using PixelBufferPtr = std::shared_ptr<std::vector<uint8_t>>;
    auto *pixelBufferHolder = new PixelBufferPtr(picture.pixelBufferPtr);
    QImage image(pixelBufferHolder->get()->data(), picture.width, picture.height, picture.strideBytes,
                 QImage::Format_RGBX8888, [](void *holder) { delete static_cast<PixelBufferPtr *>(holder); },
                 pixelBufferHolder);
    QMetaObject::invokeMethod(
            this,
            [this, image, frameTimeMs]() {
                pendingPictureCount.fetch_sub(1);
                emit pictureReady(image, frameTimeMs);
            },
            Qt::QueuedConnection);
}
