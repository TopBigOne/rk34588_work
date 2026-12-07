// cam_dual_stream_push 的全部参数：按设计文档（doc/0_设计.md）写死，不做命令行参数
#pragma once

#include <rockchip/rk_venc_cmd.h> // MppEncRotationCfg（MPP_ENC_ROT_270 等）

// ---------- 摄像头 ----------
// ISP0 的 mainpath 节点（/dev/video-camera0 指向它），IMX415 接在 ISP0 上。2026-12-07 media-ctl 实测
inline constexpr const char *kCameraDevicePath = "/dev/video22";
inline constexpr int kCameraWidth = 1920;
inline constexpr int kCameraHeight = 1080;
// 开头丢几帧：缓冲区里可能还是上一次采集留下的旧画面，3A 也还没收敛（推断，沿用 N13 的值）
inline constexpr int kSkipFrameCount = 10;

// ---------- 两路码流共用 ----------
inline constexpr int kFps = 30;
inline constexpr int kGop = 30; // 每 30 帧一个 IDR：播放端中途加入，最多等 1 秒就能出画面
// 编码器读帧时把画面逆时针转 270°（MPP_ENC_ROT_270 = 3）。摄像头侧着装，Day 3（2026-10-18）实测 3 画面才是正的。
// 旋转后输出的宽高对调：1920×1080 → 1080×1920；送给编码器的 width / height / stride 仍填旋转前的
inline constexpr int kRotation = MPP_ENC_ROT_270;

// ---------- 主码流：摄像头原图直接编 ----------
inline constexpr int kMainBps = 4 * 1000 * 1000;
inline constexpr const char *kMainUrl = "rtsp://127.0.0.1:554/live/main";

// ---------- 子码流：RGA 先缩小，再编 ----------
inline constexpr int kSubWidth = 640; // 旋转前的宽高；编码器旋转后输出 360×640
inline constexpr int kSubHeight = 360;
inline constexpr int kSubBps = 512 * 1000;
inline constexpr const char *kSubUrl = "rtsp://127.0.0.1:554/live/sub";

// ---------- 统计 ----------
inline constexpr int kStatsIntervalFrames = 300; // 每 300 帧（30 fps 下 10 秒）打印一行统计
