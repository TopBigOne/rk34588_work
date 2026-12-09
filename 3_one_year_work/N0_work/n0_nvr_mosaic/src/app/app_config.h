//
// Created by DEV on 2026/12/2.
//

/*
 * 各个里程碑用到的输入文件、输出路径和参数，集中放在这里，改测试素材只改这一个文件。
 * inline constexpr（C++17）：编译期常量，写在头文件里被多个 .cpp 包含，链接时也只有一份
 */
#pragma once

#include <cstddef> // size_t
#include <rockchip/rk_mpi.h> // MppCodingType

/** M1～M4 的一路输入：码流文件和它的格式 */
struct ChannelInput {
    const char* streamPath; // 板子上的码流文件路径
    MppCodingType codingType; // MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
};

inline constexpr int kChannelCount = 4; // 一共几路

// 4 路输入：格式（H.264 / H.265）、分辨率（1080p / 720p）不全一样，解出来的 stride 也各不相同
// （M1 实测：ch0 1920x1088，ch1 1280x720，ch3 2304x1080，见 m1流程.md 的日志）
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

/**
 * M5 的一路输入：比 ChannelInput 多了时间信息——帧率（用来打时间戳）和人为停顿（模拟断流）
 */
struct TimedChannelInput {
    const char* streamPath; // 板子上的码流文件路径
    MppCodingType codingType; // 码流格式
    int fps; // 这一路的帧率，按它打时间戳：第 N 帧的 pts = N × 1000000 / fps 微秒
    int stallAtFrameIndex; // 第几帧（从 0 开始）放进队列之前人为停顿；-1 = 不停
    int stallDurationMs; // 停多久，单位毫秒
};

// 4 路内容都来自 aaa.264（约 60 秒），帧率不同：
//   ch0 30 fps 原文件：和主时钟同速，每一拍都换新帧
//   ch1 15 fps，902 帧（make_m5_inputs.sh 转出，隔一帧取一帧）：每帧显示两拍，另一拍是“重复”
//   ch2 60 fps，3606 帧（make_m5_inputs.sh 转出，每帧复制一次）：每一拍有两帧到点，只显示新的，旧的算“丢弃”
//   ch3 30 fps 原文件，解到第 300 帧时人为停 2 秒：停的时候格子不动（重复），恢复后积压的帧丢掉追上时钟
inline constexpr TimedChannelInput kM5ChannelInputs[kChannelCount] = {
    {"/userdata/av/aaa.264", MPP_VIDEO_CodingAVC, 30, -1, 0},
    {"/userdata/av/n0_ch1_15fps.h264", MPP_VIDEO_CodingAVC, 15, -1, 0},
    {"/userdata/av/n0_ch2_60fps.h264", MPP_VIDEO_CodingAVC, 60, -1, 0},
    {"/userdata/av/aaa.264", MPP_VIDEO_CodingAVC, 30, 300, 2000},
};

inline constexpr int kM5MosaicFps          = 30; // 拼图的节拍：每秒拼 30 张大图（主时钟每 1/30 秒一拍）
inline constexpr const char* kM5OutputPath = "/userdata/av/mosaic_m5.h265";
