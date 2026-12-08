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
 * @brief 用解码好的帧填 Nv12Picture：buffer、宽高、stride 都从帧里读出来
 * @param decodedFrame [in] 解码器交出来的一帧，必须带 buffer，不能是只带 EOS 的空帧
 * @param picture [out] 填好的画面描述；返回 false 时内容不确定，不要用
 * @return true = 成功；false = 帧不是 NV12，或者帧里没有 buffer（原因已经打印）
 * @note 不拷贝像素：picture.mppBuf 直接指向解码帧原来的那块 buffer，不负责释放；帧释放以后 picture 就不能再用
 */
bool fillNv12Picture(MppFrame decodedFrame, Nv12Picture& picture);

/**
 * @brief 用 CPU 把整张 NV12 画面的像素涂黑：Y 平面写 16，UV 平面写 128
 * @param picture [in] 要涂黑的画面；picture.mppBuf 必须已经有 buffer。函数改的是 buffer 里的像素，picture 的字段不变
 * @return true = 成功；false = mpp_buffer_get_ptr 拿不到 CPU 地址（原因已经打印）
 * @note 和 fillNv12Picture 不同：那个只填 Nv12Picture 的字段，不碰像素；这个改的是像素
 */
bool paintNv12PictureToBlack(const Nv12Picture& picture);
