// 来源：1_base_work/day4_rga/src/camera/camera_capture.h；按 Day 5 起的命名规范整理（kBufCount、cameraBufs），
// 加了 getCaptureTimeUs 用的 dequeue 时刻
#pragma once

#include <linux/videodev2.h>
#include <rockchip/rk_mpi.h>

// 一块摄像头 buffer：V4L2 导出的 dma-buf fd + 用这个 fd 包装出来的 MppBuffer（零拷贝送编码器）
struct CameraBuf {
    int dmaFd = -1;
    MppBuffer mppBuffer = nullptr;
};

/**
 * V4L2 采集（MMAP 方式申请 buffer → EXPBUF 导出 dma-buf → 导入成 MppBuffer）。
 * 用法：openAndStart → 循环 { dequeueFilledBuffer → 用 getMppBuffer(序号) 编码 → queueBuffer(序号) }
 */
class CameraCapture {
public:
    static constexpr int kBufCount = 4;

    CameraCapture() = default;
    ~CameraCapture();
    CameraCapture(const CameraCapture &) = delete;
    CameraCapture &operator=(const CameraCapture &) = delete;

    /**
     * @brief 打开摄像头节点，设置 NV12 格式，申请并导出 4 块 buffer，全部入队后开始采集
     * @param[in] devicePath      例如 "/dev/video22"
     * @param[in] requestedWidth  要的宽（驱动可能改，用 getWidth 拿实际值）
     * @param[in] requestedHeight 要的高
     * @return true = 成功
     */
    bool openAndStart(const char *devicePath, int requestedWidth, int requestedHeight);

    /**
     * @brief 阻塞等一块拍好的 buffer（VIDIOC_DQBUF）
     * @return buffer 序号 0～3；-1 = 失败
     */
    int dequeueFilledBuffer();

    /**
     * @brief 把用完的 buffer 还给驱动（VIDIOC_QBUF）
     * @param[in] bufIndex buffer 序号
     * @return true = 成功
     */
    bool queueBuffer(int bufIndex);

    MppBuffer getMppBuffer(int bufIndex) const { return cameraBufs[bufIndex].mppBuffer; }
    int getWidth() const { return width; }
    int getHeight() const { return height; }
    int getHorStride() const { return horStride; }
    int getVerStride() const { return verStride; }

private:
    int videoFd = -1;
    bool isStreaming = false;
    CameraBuf cameraBufs[kBufCount];
    int width = 0;
    int height = 0;
    int horStride = 0;
    int verStride = 0;
};
