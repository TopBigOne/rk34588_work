//
// Created by DEV on 2026/12/8.
//
#pragma once

/**
 * @brief 4 路不同帧率的码流 → 按主时钟拼 2×2 大图 → MPP 编码成 H.265，写进 outputPath（M5 两种输出共用）
 * @param[in] outputPath  输出路径：普通文件或 FIFO
 * @param[in] tag         日志标签，例如 "M5"
 * @return 0 = 成功；1 = 失败（原因已经打印）
 * @note 和 runMosaicEncodePipeline 的区别：输入是 kM5ChannelInputs（带帧率和人为停顿），
 *       拼图节奏由主时钟决定（每 1/30 秒一张），所以总用时约等于片长（约 60 秒），不是能多快就多快
 */
int runMosaicByClockEncodePipeline(const char* outputPath, const char* tag);

/**
 * @brief M5：按主时钟拼图编码，输出到文件 kM5OutputPath
 * @return 0 = 成功；1 = 失败
 * @note 解决的问题：4 路摄像头步调不一致（15 / 30 / 60 fps、一路中途卡 2 秒），怎么拼到同一张画面里。
 *       2026-12-09 上板：1804 张，60185 ms；15 fps 那路重复 901，60 fps 那路丢弃 1802，卡 2 秒那路重复 55、丢弃 55
 */
int runM5MosaicByClock();

/**
 * @brief M5 上屏版：按主时钟拼图编码，写进 FIFO kM4FifoPath
 * @return 0 = 成功；1 = 失败
 * @note 本函数只写 FIFO，上屏是 gst-launch-1.0 做的（同 M4）。
 *       要用 run_m4_on_board_with_mac.sh m5screen 运行：脚本先建 FIFO、先起 gst，再起本程序
 */
int runM5MosaicByClockToFifo();
