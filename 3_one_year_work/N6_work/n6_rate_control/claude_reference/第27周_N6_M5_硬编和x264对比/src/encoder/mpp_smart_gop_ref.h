#pragma once

#include <rockchip/rk_mpi.h>

// 照 rk_code/external/mpp/utils/mpi_enc_utils.c 第 854 行 mpi_enc_gen_smart_gop_ref_cfg 自己写：
// 1 个长期参考帧（每 gopFrameCount 帧的 I 帧）+ 每 virtualIntraIntervalFrameCount 帧一个“虚拟 I 帧”
// （其实是只参考长期参考帧的 P 帧）。refCfg 由调用方 mpp_enc_ref_cfg_init / deinit。
// 返回 true = 每一步都成功
bool buildSmartGopRefCfg(MppEncRefCfg refCfg, int gopFrameCount, int virtualIntraIntervalFrameCount);
