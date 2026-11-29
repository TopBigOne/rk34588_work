// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/camera/camera_capture.h（再往前是 Day 4）
// 来源：1_base_work/day4_rga/src/camera/camera_capture.h（按 Day 5 起的命名改：常量 kBufCount、数组 cameraBufs）
#pragma once

#include <linux/videodev2.h>
#include <rockchip/rk_mpi.h>

struct CameraBuf {
    int dmaFd = -1;
    MppBuffer mppBuffer = nullptr; // 用 dma-buf fd 导入的 MppBuffer，编码器直接读（零拷贝）
};

class CameraCapture {
public:
    static constexpr int kBufCount = 4;
    CameraCapture() = default;
    ~CameraCapture();
    CameraCapture(const CameraCapture &) = delete;
    CameraCapture &operator=(const CameraCapture &) = delete;

    bool openAndStart(const char *devicePath, int requestedWidth, int requestedHeight);
    int dequeueFilledBuffer(); // 阻塞到有一块写好的 buffer，返回序号；失败 -1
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
