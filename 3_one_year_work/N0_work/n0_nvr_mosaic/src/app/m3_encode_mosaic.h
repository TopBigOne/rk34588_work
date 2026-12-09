//
// Created by DEV on 2026/11/26.
//

#pragma once

/**
 * @brief 4 路解码 → RGA 拼 2×2 大图 → MPP 编码成 H.265，写进 outputPath（M3、M4 共用）
 * @param[in] outputPath  输出路径：M3 是普通文件，M4 是 FIFO
 * @param[in] tag         日志标签，例如 "M3"
 * @return 0 = 成功；1 = 失败（原因已经打印）
 * @note 拼图节奏由解码速度决定（composeNextMosaic），能多快就多快
 */
int runMosaicEncodePipeline(const char* outputPath, const char* tag);

/**
 * @brief M3：拼图编码，输出到文件 kM3OutputPath
 * @return 0 = 成功；1 = 失败
 * @note 2026-12-08 上板：1803 帧，114.6 fps，29806407 字节，两次 md5 一致
 */
int runM3EncodeMosaic();
