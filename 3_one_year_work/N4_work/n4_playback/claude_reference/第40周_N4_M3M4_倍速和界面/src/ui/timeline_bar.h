#pragma once

#include <QElapsedTimer>
#include <QWidget>
#include <utility>
#include <vector>

// 时间轴：画有录像的时段（绿色）和空档（灰色）、当前位置（红线）；拖动时发预览请求，松手发精确 seek
class TimelineBar : public QWidget {
    Q_OBJECT

public:
    explicit TimelineBar(QWidget *parent = nullptr);

    // 有录像的时段 [开始, 结束)，Unix 毫秒，按时间排好。显示范围 = 第一段开头到最后一段结尾
    void setSegmentRanges(std::vector<std::pair<qint64, qint64>> requestedSegmentRanges);
    void setPositionMs(qint64 requestedPositionMs); // 拖动中不跟着动
    QSize sizeHint() const override;

signals:
    void previewRequested(qint64 timeMs); // 拖动中，最多每 kPreviewIntervalMs 发一次
    void seekRequested(qint64 timeMs);    // 松手

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    qint64 convertXToTimeMs(int x) const;
    int convertTimeMsToX(qint64 timeMs) const;
    QRect getBarRect() const;

    std::vector<std::pair<qint64, qint64>> segmentRanges;
    qint64 visibleStartMs = 0;
    qint64 visibleEndMs = 1;
    qint64 positionMs = 0;
    bool isDragging = false;
    qint64 dragTimeMs = 0;
    QElapsedTimer previewThrottleTimer;
    static constexpr int kPreviewIntervalMs = 150; // 预览 seek 板子上要 100～200 ms（第 39 周 M1 实测），发快了也只是排队
};
