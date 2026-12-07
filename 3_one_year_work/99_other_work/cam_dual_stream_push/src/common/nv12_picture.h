// 来源：1_base_work/day4_rga/src/common/nv12_picture.h
// 改动：函数改驼峰（make_aligned_nv12_picture → makeAlignedNv12Picture，alloc_nv12_buffer → allocNv12Buffer）；
//      删掉推流用不到的 read_nv12_frame / write_nv12_frame
#pragma once

#include <rockchip/rk_mpi.h>

#include "common/mpp_utils.h"

/**
 * @brief 一帧 NV12 画面：画面在哪块 MppBuffer 里，以及 RGA、编码器需要的宽高和 stride
 * @note 只是"描述"，不负责释放 mppBuf。谁申请的谁释放（allocNv12Buffer 返回的 MppBufferPtr，或者 CameraCapture）
 */
struct Nv12Picture {
    MppBuffer mppBuf = nullptr; // 画面所在的 MppBuffer
    int width = 0;              // 画面宽，单位像素
    int height = 0;             // 画面高，单位像素
    int horStride = 0;          // 一行在内存里占多少字节（≥ width）
    int verStride = 0;          // Y 平面在内存里占多少行（≥ height）；UV 平面从第 verStride 行开始
};

/**
 * @brief 按"宽高都对齐到 16"的规则，描述一帧自己申请的 NV12 画面（还没有 buffer）
 * @param[in] width   画面宽，单位像素，例如 640
 * @param[in] height  画面高，单位像素，例如 360
 * @return mppBuf 为空的 Nv12Picture；stride = ALIGN(width, 16) × ALIGN(height, 16)，640×360 是 640 × 368
 * @note 摄像头的 buffer 不用这个函数：它的 stride 由驱动决定（1920 × 1080），要用 CameraCapture 返回的值
 */
Nv12Picture makeAlignedNv12Picture(int width, int height);

/**
 * @brief 从 MPP 的 buffer group 申请一块能放下 picture 的 buffer，并把它填进 picture.mppBuf
 * @param[in]     bufferGroup  从哪个 group 申请（DRM 类型，RGA、编码器都能用它的 dma-buf fd）
 * @param[in,out] picture      [in] 宽高和 stride；[out] mppBuf 指向新申请的 buffer
 * @return 管理这块 buffer 的 MppBufferPtr，离开作用域时自动 mpp_buffer_put；申请失败返回空（已打印原因）
 * @note 大小 = horStride × verStride × 1.5。返回值要接住，丢掉的话 buffer 会马上被释放
 */
MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup, Nv12Picture &picture);
