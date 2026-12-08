//
// Created by DEV on 2026/12/8.
//

#pragma once

/**
 * @brief M4：4 路解码 → RGA 拼 2×2 大图 → MPP 编码成 H.265，写进命名管道 kM4FifoPath
 * @return 0 = 成功；1 = 失败（原因已经打印）
 * @note 本函数不负责显示：画面上屏是另一个进程 gst-launch-1.0 做的。
 *       它从 FIFO 的另一头读出码流，用 MPP 硬解（mppvideodec），再交给 weston 显示到板子屏幕上（waylandsink）。
 *       调用前必须已经有一个进程以“读”的方式打开了 FIFO（gst 的 filesrc），
 *       否则程序会停在打开输出文件（fopen 写方式打开 FIFO）那一步一直等。
 *       所以要用 run_m4_on_board_with_mac.sh 运行：它先建 FIFO、先起 gst，再起本程序
 */
int runM4EncodeMosaicToFifo();
