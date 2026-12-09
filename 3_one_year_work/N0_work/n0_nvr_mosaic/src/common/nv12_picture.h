//
// Created by DEV on 2026/12/3.
//

/*
 * NV12 画面的描述（Nv12Picture）和几个操作它的函数。
 *
 * NV12 在内存里的样子（horStride = 一行占的字节数，verStride = Y 平面占的行数）：
 *
 *   ┌──────── horStride ────────┐
 *   │ Y Y Y ... (width) │ 留白   │ ┐
 *   │ ...               │       │ │ verStride 行（前 height 行是画面）
 *   ├───────────────────┴───────┤ ┘
 *   │ U V U V ... (width)│ 留白  │ ┐ verStride / 2 行（前 height / 2 行是画面）
 *   │ ...                │      │ ┘ 2×2 个像素共用一组 UV
 *   └───────────────────────────┘
 *
 * 一帧占 horStride × verStride × 3 / 2 字节。
 */

#pragma once

#include "common/mpp_utils.h" // MppBuffer、MppBufferPtr

/**
 * @brief 一帧 NV12 画面：画面在哪块 MppBuffer 里，以及 RGA、编码器、写文件时需要的宽高和 stride
 * @note 只是"描述"，不负责释放 mppBuf。谁申请的谁释放（allocNv12Buffer 返回的 MppBufferPtr，或者解码器的内存池）
 */
struct Nv12Picture {
    MppBuffer mppBuf = nullptr; // 画面所在的 MppBuffer（MPP 的 buffer 句柄，背后是一块 DMA 内存）
    int width        = 0; // 画面宽，单位像素
    int height       = 0; // 画面高，单位像素
    int horStride    = 0; // 一行在内存里占多少字节（≥ width）；NV12 每个 Y 一字节，所以也等于一行占多少个像素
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
 * @brief 算出一帧宽高对齐到 16 的 NV12 画面描述，不申请 buffer
 * @param[in] width   画面宽，单位像素
 * @param[in] height  画面高，单位像素
 * @return 填好宽高、stride 的 Nv12Picture；mppBuf 是 nullptr，要再调 allocNv12Buffer 才有 buffer
 * @note horStride = ALIGN(width, 16)，verStride = ALIGN(height, 16)。例：1920x1080 → 1920x1088。
 *       为什么是 16：H.264 按 16x16 的宏块编码，宽高补到 16 的倍数硬件处理最省事（推断，没查到 MPP 的硬性要求）；
 *       M3 编码器的 prep:hor_stride / ver_stride 就用这两个值
 */
Nv12Picture makeAlignedNv12Picture(int width, int height);

/**
 * @brief 从 buffer 组申请一块正好放得下 picture 的 NV12 buffer，并把它记到 picture.mppBuf
 * @param[in]     bufferGroup  从哪个 buffer 组申请（mpp_buffer_group_get_internal 拿到的组）
 * @param[in,out] picture      [in] 用它的 horStride、verStride 算大小；[out] 成功时 mppBuf 指向新 buffer，失败时是 nullptr
 * @return 新 buffer 的 MppBufferPtr，析构时自动还回 buffer 组；失败返回空的 MppBufferPtr（已打印原因）
 * @note 大小 = horStride × verStride × 3 / 2 字节。picture.mppBuf 只是借用，返回的 MppBufferPtr 必须比 picture 活得久
 */
MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup, Nv12Picture& picture);

/**
 * @brief 用解码好的帧填 Nv12Picture：buffer、宽高、stride 都从帧里读出来
 * @param[in]  decodedFrame  解码器交出来的一帧，必须带 buffer，不能是只带 EOS 的空帧
 * @param[out] picture       填好的画面描述；返回 false 时内容不确定，不要用
 * @return true = 成功；false = 帧不是 NV12，或者帧里没有 buffer（原因已经打印）
 * @note 不拷贝像素：picture.mppBuf 直接指向解码帧原来的那块 buffer，不负责释放；帧释放以后 picture 就不能再用
 */
bool fillNv12Picture(MppFrame decodedFrame, Nv12Picture& picture);

/**
 * @brief 用 CPU 把整张 NV12 画面的像素涂黑：Y 平面写 16，UV 平面写 128
 * @param[in] picture  要涂黑的画面；picture.mppBuf 必须已经有 buffer。函数改的是 buffer 里的像素，picture 的字段不变
 * @return true = 成功；false = mpp_buffer_get_ptr 拿不到 CPU 地址（原因已经打印）
 * @note 和 fillNv12Picture 不同：那个只填 Nv12Picture 的字段，不碰像素；这个改的是像素
 */
bool paintNv12PictureToBlack(const Nv12Picture& picture);
