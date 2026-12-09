//
// Created by DEV on 2026/11/26.
//

/*
 * 用 RGA（瑞芯微的 2D 图像硬件：缩放、拷贝、格式转换）往一张大图里贴画面：
 * 把一帧缩放后贴进大图里指定的格子。compositor 的意思是"合成器"，把几路画面合成一张
 */
#pragma once
#include "common/nv12_picture.h"

/**
 * @brief 用 RGA 把 srcPicture 整帧缩放到 dstRect 那么大，写进 dstPicture 的 dstRect 位置
 * @param[in] srcPicture  源画面（一般是解码帧），必须有 mppBuf
 * @param[in] dstPicture  目标大图，必须有 mppBuf。函数改的是它 buffer 里 dstRect 范围内的像素，字段不变
 * @param[in] dstRect     大图里的格子，单位像素；NV12 要求 x、y、宽、高都是偶数
 * @return true = 成功；false = 导入 buffer、参数检查或 RGA 执行失败（已打印原因）
 * @note 同步执行：函数返回时 RGA 已经写完。dstRect 外面的像素不动。
 *       零拷贝：RGA 通过 dma-buf fd 直接读写两块 buffer，CPU 不碰像素
 */
bool resizeNv12IntoRectByRga(const Nv12Picture& srcPicture, const Nv12Picture& dstPicture, const PictureRect& dstRect);
