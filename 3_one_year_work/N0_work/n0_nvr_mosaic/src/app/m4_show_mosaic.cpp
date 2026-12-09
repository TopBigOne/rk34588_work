//
// Created by DEV on 2026/12/8.
//

#include "app/m4_show_mosaic.h"

#include "app/app_config.h"
#include "app/m3_encode_mosaic.h"

/**
 * @brief M4：拼图编码，输出写进 FIFO
 * @return 0 = 成功；1 = 失败（原因已经打印）
 * @note 和 M3 是同一条流水线（runMosaicEncodePipeline），只是输出路径从普通文件换成 FIFO。
 *       本函数只管写，显示到板子屏幕上的是另一个进程 gst-launch-1.0：
 *       filesrc 读 FIFO → h265parse 切帧 → mppvideodec 硬解 → waylandsink 交给 weston 上屏。
 *       FIFO（命名管道，mkfifo 建出来的特殊文件）本身不存数据：一个进程往里写，另一个进程从里读，数据不落盘。
 *       两点要注意：
 *       1. fopen 以写方式打开 FIFO 时，如果还没有读的一方，会一直阻塞到对方打开为止；
 *       2. 写进去的是裸 H.265 码流，没有时间戳。写之前推断 gst 会拿到一帧就显示一帧（快放），
 *          2026-12-09 上板实测不是：1803 帧用时 60048 ms，gst 按正常速度播，FIFO 写满后本程序被拖成了实时（背压）。
 *          屏幕画面还待用户确认（README.md 的 M4 一行）
 */
int runM4EncodeMosaicToFifo() {
    return runMosaicEncodePipeline(kM4FifoPath, "M4");
}
