#pragma once

#include <QLabel>
#include <QWidget>
#include <atomic>

#include "ui/video_widget.h"
#include "video/rgbx_picture.h"

// 2×2 预览窗口：上面 VideoWidget 显示拼图，下面一行状态字（每路在线 / 断开、录了几段、检测帧数）
class NvrWindow : public QWidget {
    Q_OBJECT

public:
    explicit NvrWindow(QWidget *parent = nullptr);

    // 拼图线程里调用：包成 QImage（不复制像素）post 到主线程显示。
    // 主线程还没显示完上一张就丢掉这一张，不排队（界面慢时事件越堆越多，内存会一直涨）
    void postMosaicPicture(const RgbxPicture &mosaicPicture);
    void setStatusText(const QString &statusText);
    int64_t getDroppedPictureCount() const { return droppedPictureCount.load(); }

private:
    VideoWidget *videoWidget = nullptr; // 由 Qt 的父子关系释放
    QLabel *statusLabel = nullptr;
    std::atomic<bool> isPicturePending{false};
    std::atomic<int64_t> droppedPictureCount{0};
};
