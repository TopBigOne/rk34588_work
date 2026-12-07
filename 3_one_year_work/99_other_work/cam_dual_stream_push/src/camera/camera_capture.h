// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/camera/camera_capture.h
// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/camera/camera_capture.h（再往前是 Day 4）
// 来源：1_base_work/day4_rga/src/camera/camera_capture.h（按 Day 5 起的命名改：常量 kBufCount、数组 cameraBufs）
#pragma once

#include <cstdint>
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
    /**
     * @brief 阻塞到有一块写好画面的 buffer，从驱动取出来（VIDIOC_DQBUF）
     * @param[out] captureTimeUs  这一帧的采集时间，单位微秒。取自 v4l2_buffer.timestamp，
     *                            按 V4L2 规定是单调时钟（CLOCK_MONOTONIC，开机起算）而不是墙上时间，
     *                            只能用来算两帧之间的间隔（推断；main 在第一帧打印它和 steady_clock 的差来核对）
     * @return 取出的 buffer 序号（0 ～ kBufCount-1）；失败返回 -1（已打印原因）
     * @note 用完要 queueBuffer() 还给驱动，否则 4 块都被占着，驱动没地方写，采集会停
     */
    int dequeueFilledBuffer(int64_t &captureTimeUs);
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
