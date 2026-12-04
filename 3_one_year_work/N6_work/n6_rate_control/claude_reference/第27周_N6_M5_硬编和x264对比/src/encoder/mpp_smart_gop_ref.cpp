#include "encoder/mpp_smart_gop_ref.h"

#include <cstring>

#include "common/mpp_utils.h"

bool buildSmartGopRefCfg(MppEncRefCfg refCfg, int gopFrameCount, int virtualIntraIntervalFrameCount) {
    MppEncRefLtFrmCfg longTermRefs[4];
    MppEncRefStFrmCfg shortTermRefs[16];
    memset(longTermRefs, 0, sizeof(longTermRefs));
    memset(shortTermRefs, 0, sizeof(shortTermRefs));

    // 和 mpi_enc_utils.c 一样先声明最多 1 个长期配置、8 个短期配置
    MPP_CHECK(mpp_enc_ref_cfg_set_cfg_cnt(refCfg, 1, 8), false);

    // 长期参考：每 gopFrameCount 帧（也就是每个真 I 帧）存成长期参考帧 0，后面的帧都可以回头参考它
    longTermRefs[0].lt_idx = 0;
    longTermRefs[0].temporal_id = 0;
    longTermRefs[0].ref_mode = REF_TO_PREV_LT_REF;
    longTermRefs[0].lt_gap = gopFrameCount;
    longTermRefs[0].lt_delay = 0;
    MPP_CHECK(mpp_enc_ref_cfg_add_lt_cfg(refCfg, 1, longTermRefs), false);

    // 短期参考：一个周期 = virtualIntraIntervalFrameCount 帧，循环使用
    int shortTermCount = 0;
    // 周期第 1 帧：参考前一个 I 帧（长期参考帧）→ 这就是“虚拟 I 帧”，丢了前面的 P 帧也能解
    shortTermRefs[shortTermCount].is_non_ref = 0;
    shortTermRefs[shortTermCount].temporal_id = 0;
    shortTermRefs[shortTermCount].ref_mode = REF_TO_PREV_INTRA;
    shortTermRefs[shortTermCount].ref_arg = 0;
    shortTermRefs[shortTermCount].repeat = 0;
    shortTermCount++;

    // 周期中间 vi_len - 2 帧：普通 P 帧，参考前一个参考帧
    if (virtualIntraIntervalFrameCount > 1) {
        shortTermRefs[shortTermCount].is_non_ref = 0;
        shortTermRefs[shortTermCount].temporal_id = 0;
        shortTermRefs[shortTermCount].ref_mode = REF_TO_PREV_REF_FRM;
        shortTermRefs[shortTermCount].ref_arg = 0;
        shortTermRefs[shortTermCount].repeat = virtualIntraIntervalFrameCount - 2;
        shortTermCount++;
    }

    // 和 mpi_enc_utils.c 一样，最后再放一个参考 I 帧的配置（推断：作为循环的结束项，上板用 KEY_ENC_USE_LTR 看虚拟 I 帧的位置确认）
    shortTermRefs[shortTermCount].is_non_ref = 0;
    shortTermRefs[shortTermCount].temporal_id = 0;
    shortTermRefs[shortTermCount].ref_mode = REF_TO_PREV_INTRA;
    shortTermRefs[shortTermCount].ref_arg = 0;
    shortTermRefs[shortTermCount].repeat = 0;
    shortTermCount++;
    MPP_CHECK(mpp_enc_ref_cfg_add_st_cfg(refCfg, shortTermCount, shortTermRefs), false);

    // 检查配置是否合法，同时算出要几个参考帧缓冲（DPB）
    MPP_CHECK(mpp_enc_ref_cfg_check(refCfg), false);
    return true;
}
