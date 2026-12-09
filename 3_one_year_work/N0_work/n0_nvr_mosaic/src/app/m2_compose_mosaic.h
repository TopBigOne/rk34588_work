//
// Created by DEV on 2026/12/5.
//
#pragma once

/**
 * @brief M2：4 路解码 → RGA 拼成 2×2 大图，抽第 30、300 张存成 NV12 原始文件（kM2SnapshotPath）
 * @return 0 = 成功；1 = 失败（原因已经打印）
 * @note 不编码，拼图能多快就多快，用来测拼图速度。存下来的文件在 Mac 上用 ffplay 看（doc/check_run_result.md）
 */
int runM2ComposeMosaic();
