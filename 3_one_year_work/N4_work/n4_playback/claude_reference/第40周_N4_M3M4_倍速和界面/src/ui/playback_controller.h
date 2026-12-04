#pragma once

#include <QImage>
#include <QObject>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "index/record_index.h"
#include "playback/playback_engine.h"

// 界面和回放线程之间的桥（照 Day 8 player/player_controller）：拥有 RecordIndex、PlaybackEngine 和回放线程；
// 回放线程交来的帧在回放线程里用 RGA 转成 RGBX，包成 QImage，排进 UI 线程再发信号
class PlaybackController : public QObject {
    Q_OBJECT

public:
    explicit PlaybackController(std::string requestedDatabaseFilePath, QObject *parent = nullptr);
    ~PlaybackController() override; // 先 stop + join 回放线程

    std::vector<int> listChannels() const;
    // 停掉当前通道，加载新通道的时间轴并启动回放线程（还没 seek，不出画面）
    bool openChannel(int channelIndex);
    const RecordingTimeline *getTimeline() const { return enginePtr ? &enginePtr->getTimeline() : nullptr; }

public slots:
    void seekTo(qint64 timeMs);
    void previewAt(qint64 timeMs);
    void setRate(double rate);
    void setPaused(bool shouldPause);
    void setOutputSize(int widgetWidth, int widgetHeight); // 画面区域大小变了

signals:
    void pictureReady(const QImage &picture, qint64 frameTimeMs);
    void gapSkipped(qint64 gapStartMs, qint64 gapEndMs);
    void playbackEnded();
    void warningRaised(const QString &warningText);

private:
    void stopPlaybackThread();
    void handleFrameFromEngine(MppFrame decodedFrame, int64_t frameTimeMs); // 回放线程里调用

    std::string databaseFilePath;
    RecordIndex recordIndex;
    std::unique_ptr<PlaybackEngine> enginePtr;
    std::thread playbackThread;
    std::atomic<int> outputAreaWidth{1072};
    std::atomic<int> outputAreaHeight{604};
    std::atomic<int> pendingPictureCount{0}; // 排在 UI 线程还没显示的帧
    static constexpr int kMaxPendingPictureCount = 2;
};
