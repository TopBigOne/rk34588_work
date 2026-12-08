//
// Created by DEV on 2026/12/2.
//

#pragma once

#include <cstddef>
#include <rockchip/rk_mpi.h>

struct ChannelInput {
    const char* streamPath;
    MppCodingType codingType;
};

inline constexpr int kChannelCount = 4;

inline constexpr ChannelInput kChannelInputs[kChannelCount] = {
    {"/userdata/av/aaa.264", MPP_VIDEO_CodingAVC},
    {"/userdata/av/out_720p.h265", MPP_VIDEO_CodingHEVC},
    {"/userdata/av/main_1080p.h264", MPP_VIDEO_CodingAVC},
    {"/userdata/av/out.h265", MPP_VIDEO_CodingHEVC},
};

// 每一路的帧队列最多排几帧。每排着一帧就占着那一路解码器内存池（24 块）里的一块
inline constexpr size_t kFrameQueueCapacity = 4;

// 大图：1920×1080，切成 2 列 × 2 行，每格 960×540
inline constexpr int kMosaicWidth       = 1920;
inline constexpr int kMosaicHeight      = 1080;
inline constexpr int kMosaicColumnCount = 2;
inline constexpr int kMosaicRowCount    = 2;

// M2：抽两张大图存成 NV12 原始数据。第 30 张时 4 路都在动；第 300 张时 ch2、ch3 早就播完了（只有 60 帧）
inline constexpr int kM2SnapshotMosaicIndexes[] = {30, 300};
inline constexpr const char* kM2SnapshotPath    = "/userdata/av/mosaic_m2_snapshots.yuv";

// M3：大图编码成 H.265 文件
inline constexpr const char* kM3OutputPath = "/userdata/av/mosaic.h265";
inline constexpr int kMosaicBps            = 4 * 1000 * 1000; // 目标码率，单位 bit/s（4 Mbps）
inline constexpr int kMosaicFps            = 30; // 帧率：4 路输入都是 30 fps
inline constexpr int kMosaicGop            = 60; // 每 60 帧一个 I 帧（30 fps 下 2 秒）


// M4：编码输出写进这个命名管道（FIFO），板子上的 gst-launch-1.0 从另一头读出来解码、显示到屏幕。
// 放 /tmp：FIFO 只是一个“通道”，不占磁盘空间；路径必须和 run_m4_on_board_with_mac.sh 里的 FIFO_PATH 一样
inline constexpr const char* kM4FifoPath = "/tmp/n0_mosaic.fifo";
