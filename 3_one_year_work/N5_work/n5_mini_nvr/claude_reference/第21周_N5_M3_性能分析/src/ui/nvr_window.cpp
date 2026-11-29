#include "ui/nvr_window.h"

#include <QImage>
#include <QVBoxLayout>
#include <memory>
#include <vector>

NvrWindow::NvrWindow(QWidget *parent) : QWidget(parent) {
    videoWidget = new VideoWidget(this);
    statusLabel = new QLabel(this);
    statusLabel->setStyleSheet("QLabel { background: black; color: white; padding: 4px; }");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(videoWidget, 1);
    layout->addWidget(statusLabel, 0);
}

// QImage 析构时调用：放掉对像素 buffer 的引用
static void releasePixelBuffer(void *pixelBufferPtrHolder) {
    delete static_cast<std::shared_ptr<std::vector<uint8_t>> *>(pixelBufferPtrHolder);
}

void NvrWindow::postMosaicPicture(const RgbxPicture &mosaicPicture) {
    bool expectedPending = false;
    if (!isPicturePending.compare_exchange_strong(expectedPending, true)) {
        droppedPictureCount++;
        return;
    }
    // QImage 直接用 RgbxPicture 的像素内存：再持有一份 shared_ptr，QImage 析构时（releasePixelBuffer）放掉
    auto *pixelBufferPtrHolder = new std::shared_ptr<std::vector<uint8_t>>(mosaicPicture.pixelBufferPtr);
    QImage image((*pixelBufferPtrHolder)->data(), mosaicPicture.width, mosaicPicture.height, mosaicPicture.strideBytes,
                 QImage::Format_RGBX8888, releasePixelBuffer, pixelBufferPtrHolder);
    // QueuedConnection：lambda 在主线程（Qt 事件循环）里执行，VideoWidget 只能在主线程里碰
    QMetaObject::invokeMethod(
            this,
            [this, image] {
                videoWidget->showPicture(image);
                isPicturePending = false;
            },
            Qt::QueuedConnection);
}

void NvrWindow::setStatusText(const QString &statusText) {
    statusLabel->setText(statusText);
}
