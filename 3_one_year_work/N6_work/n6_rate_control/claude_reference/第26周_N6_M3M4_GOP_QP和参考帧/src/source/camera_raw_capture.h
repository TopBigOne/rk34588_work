#pragma once

// 从 1_base_work/day4_rga/src/camera/camera_capture.cpp 改来：不导出 dma-buf、不进 MPP，
// 只 mmap 拿到地址，把 NV12 去掉每行末尾的填充后原样写文件（文件里每行正好 width 字节）。
// 开头 warmupFrameCount 帧丢掉（自动曝光还没稳定）。
// 返回 true = 写够了 frameCount 帧
bool captureRawNv12ToFile(const char *devicePath, int requestedWidth, int requestedHeight, const char *outputPath,
                          int frameCount, int warmupFrameCount);
