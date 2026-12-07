//
// Created by DEV on 2026/12/3.
//

#include "common/mpp_utils.h"

#pragma once

/**
 * @brief 一帧 NV12 画面：画面在哪块 MppBuffer 里，以及 RGA、编码器、写文件时需要的宽高和 stride
 * @note 只是"描述"，不负责释放 mppBuf。谁申请的谁释放（allocNv12Buffer 返回的 MppBufferPtr，或者解码器的内存池）
 */
struct Nv12Picture {
    MppBuffer mppBuf = nullptr; // 画面所在的 MppBuffer
    int width        = 0; // 画面宽，单位像素
    int height       = 0; // 画面高，单位像素
    int horStride    = 0; // 一行在内存里占多少字节（≥ width）
    int verStride    = 0; // Y 平面在内存里占多少行（≥ height）；UV 平面从第 verStride 行开始
};

/**
 * @brief 画面里的一个矩形，单位像素，左上角是 (0, 0)
 * @note 给 RGA 用时，NV12 的 x、y、width、height 都必须是偶数（UV 是 2×2 个像素共用一组）
 */
struct PictureRect {
    int x      = 0; // 左上角横坐标
    int y      = 0; // 左上角纵坐标
    int width  = 0; // 宽
    int height = 0; // 高
};

/**
 * 描述一帧宽高对齐到 16 的 NV12 画面（还没有 buffer）
 * @param width
 * @param height
 * @return
 */
Nv12Picture makeAlignedNv12Picture(int width, int height);

/**
 * 从buffer组 申请一块NV12 buffer
 * @param bufferGroup
 * @param picture
 * @return
 */
MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup,  Nv12Picture &picture);

/**
 * 把解码帧描述成Nv12Picture
 * @param decodeFrame
 * @param picture
 * @return
 */
bool describeDecodeFrame(MppFrame decodeFrame, Nv12Picture& picture);

/**
 * 用CPU把画面涂黑
 * @param picture
 * @return
 */
bool fillNv12PictureBlack(const Nv12Picture& picture);
