//
// Created by DEV on 2026/12/8.
//
#pragma once

/**
 * 1:------>4路不同帧率
 * 2:------>按主时钟对齐2x2
 * 3:------>编码成H.265 写进outputPath
 * @param outputPath
 * @param tag
 * @return
 */
int runAlignedMosaicPipeline(const char *outputPath,const char *tag);

/**
 * M5 干了什么？4 路摄像头步调不一致，怎么拼到同一张画面里
 * @return
 */
int  runM5AlignedMosaic();

/**
 * M5: 上屏幕：输出到FIFO  kM4FifoPath, 用run_m4_on_board_with_mac.sh mScreen 运行
 * @return
 */
int runM5AlignedMosaicOnScreen();