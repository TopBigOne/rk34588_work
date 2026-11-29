#include "ui/timeline_bar.h"

#include <QDateTime>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>

TimelineBar::TimelineBar(QWidget *parent) : QWidget(parent) { setMinimumHeight(140); }

QSize TimelineBar::sizeHint() const { return QSize(800, 160); }

void TimelineBar::setSegmentRanges(std::vector<std::pair<qint64, qint64>> requestedSegmentRanges) {
    segmentRanges = std::move(requestedSegmentRanges);
    if (!segmentRanges.empty()) {
        visibleStartMs = segmentRanges.front().first;
        visibleEndMs = std::max(segmentRanges.back().second, visibleStartMs + 1);
    }
    update();
}

void TimelineBar::setPositionMs(qint64 requestedPositionMs) {
    positionMs = requestedPositionMs;
    if (!isDragging) {
        update();
    }
}

QRect TimelineBar::getBarRect() const { return QRect(20, 50, width() - 40, 50); } // 上面写时间，下面写刻度

qint64 TimelineBar::convertXToTimeMs(int x) const {
    const QRect barRect = getBarRect();
    const int clampedX = std::clamp(x, barRect.left(), barRect.right());
    const double ratio = static_cast<double>(clampedX - barRect.left()) / std::max(1, barRect.width() - 1);
    return visibleStartMs + static_cast<qint64>(ratio * (visibleEndMs - visibleStartMs));
}

int TimelineBar::convertTimeMsToX(qint64 timeMs) const {
    const QRect barRect = getBarRect();
    const double ratio = static_cast<double>(timeMs - visibleStartMs) / (visibleEndMs - visibleStartMs);
    return barRect.left() + static_cast<int>(ratio * (barRect.width() - 1));
}

void TimelineBar::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), QColor(30, 30, 30));
    const QRect barRect = getBarRect();
    painter.fillRect(barRect, QColor(85, 85, 85)); // 底色 = 空档
    for (const auto &[startMs, endMs] : segmentRanges) {
        const int leftX = convertTimeMsToX(startMs);
        const int rightX = std::max(convertTimeMsToX(endMs), leftX + 1);
        painter.fillRect(QRect(leftX, barRect.top(), rightX - leftX, barRect.height()), QColor(46, 160, 90));
    }

    // 当前位置（拖动中是手指的位置）
    const qint64 shownTimeMs = isDragging ? dragTimeMs : positionMs;
    const int positionX = convertTimeMsToX(shownTimeMs);
    painter.setPen(QPen(QColor(230, 60, 50), 4));
    painter.drawLine(positionX, barRect.top() - 8, positionX, barRect.bottom() + 8);

    // 文字：上面是当前时间，下面是两端时间
    painter.setPen(Qt::white);
    QFont textFont = painter.font();
    textFont.setPixelSize(26);
    painter.setFont(textFont);
    const QString shownText = QDateTime::fromMSecsSinceEpoch(shownTimeMs).toString("HH:mm:ss");
    painter.drawText(QRect(0, 8, width(), 36), Qt::AlignHCenter, (isDragging ? "拖到 " : "") + shownText);
    painter.drawText(QRect(barRect.left(), barRect.bottom() + 6, 300, 36), Qt::AlignLeft,
                     QDateTime::fromMSecsSinceEpoch(visibleStartMs).toString("MM-dd HH:mm:ss"));
    painter.drawText(QRect(barRect.right() - 300, barRect.bottom() + 6, 300, 36), Qt::AlignRight,
                     QDateTime::fromMSecsSinceEpoch(visibleEndMs).toString("MM-dd HH:mm:ss"));
}

// 触摸屏：Qt 默认把单指触摸转成鼠标事件（没开 WA_AcceptTouchEvents），所以只处理鼠标事件就行
void TimelineBar::mousePressEvent(QMouseEvent *event) {
    isDragging = true;
    dragTimeMs = convertXToTimeMs(event->pos().x());
    previewThrottleTimer.start();
    emit previewRequested(dragTimeMs);
    update();
}

void TimelineBar::mouseMoveEvent(QMouseEvent *event) {
    if (!isDragging) {
        return;
    }
    dragTimeMs = convertXToTimeMs(event->pos().x());
    if (previewThrottleTimer.elapsed() >= kPreviewIntervalMs) {
        previewThrottleTimer.restart();
        emit previewRequested(dragTimeMs);
    }
    update();
}

void TimelineBar::mouseReleaseEvent(QMouseEvent *event) {
    if (!isDragging) {
        return;
    }
    isDragging = false;
    dragTimeMs = convertXToTimeMs(event->pos().x());
    positionMs = dragTimeMs;
    emit seekRequested(dragTimeMs);
    update();
}
