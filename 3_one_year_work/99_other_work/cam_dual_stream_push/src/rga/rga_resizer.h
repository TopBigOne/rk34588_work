// 来源：1_base_work/day4_rga/src/rga/rga_resizer.h（resize_nv12_by_rga → resizeNv12ByRga）
#pragma once

#include "common/nv12_picture.h"

/**
 * @brief 用 RGA 把 srcPicture 缩放到 dstPicture 的尺寸（NV12 → NV12），结果写进 dstPicture 的 buffer
 * @param[in] srcPicture  源画面（例如摄像头的 buffer），宽高、stride 要和 buffer 实际的排布一致
 * @param[in] dstPicture  目标画面：宽高决定缩到多大，buffer 由调用方申请好
 * @return true = 缩放完成；false = 导入 buffer、参数检查或缩放失败（已打印原因）
 * @note 同步调用：返回时 RGA 已经读完 src、写完 dst，src 的 buffer 可以马上还给摄像头。
 *       两块 buffer 都通过 dma-buf fd 交给 RGA 硬件直接读写，CPU 不碰像素
 */
bool resizeNv12ByRga(const Nv12Picture &srcPicture, const Nv12Picture &dstPicture);
