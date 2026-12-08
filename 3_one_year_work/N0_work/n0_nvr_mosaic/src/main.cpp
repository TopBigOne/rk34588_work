#include "app/m1_decode_channels.h"
#include "app/m2_compose_mosaic.h"
#include "app/m3_encode_mosaic.h"
#include "app/m4_show_mosaic.h"
#include "common/log.h"
#include <cstring>
#include <iostream>

static const char* const kTag = "Main";
/**
 * @brief 程序入口：按命令行第一个参数选择运行哪个里程碑（mosaic 指多画面拼接，即把 4 路画面拼成一张 2×2 大图）
 * @param argc [in] 命令行参数个数（包括程序名本身）
 * @param argv [in] 命令行参数；argv[1] 是里程碑名：m1 | m2 | m3 | m4，不写时默认 m3
 * @return 所选里程碑函数的返回值（0 = 成功，1 = 失败）；里程碑名不认识时打印用法并返回 1
 * @note m4 要用 run_m4_on_board_with_mac.sh 运行（先起 gst 读 FIFO），直接运行会停在打开 FIFO 那一步
 */
int main(int argc, char** argv) {
    const char* milestoneName = argc > 1 ? argv[1] : "m3";
    if (strcmp(milestoneName, "m1") == 0) {
        return runM1DecodeChannels();
    }
    if (strcmp(milestoneName, "m2") == 0) {
        return runM2ComposeMosaic();
    }
    if (strcmp(milestoneName, "m3") == 0) {
        return runM3EncodeMosaic();
    }
    if (strcmp(milestoneName, "m4") == 0) {
        return runM4EncodeMosaicToFifo();
    }

    LOGE(kTag, "用法：%s m1 | m2 | m3 | m4", argv[0]);
    return 1;
}
