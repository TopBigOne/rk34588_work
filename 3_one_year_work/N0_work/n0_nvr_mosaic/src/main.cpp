#include "app/m1_decode_channels.h"
#include "app/m2_compose_mosaic.h"
#include "app/m3_encode_mosaic.h"
#include "app/m4_show_mosaic.h"
#include "app/m5_mosaic_by_clock.h"
#include "app/m5_self_test.h"
#include "common/log.h"
#include <cstring> // strcmp

static const char* const kTag = "Main";

/**
 * @brief 程序入口：按命令行第一个参数选择运行哪个里程碑（mosaic 指多画面拼接，即把 4 路画面拼成一张 2×2 大图）
 * @param[in] argc  命令行参数个数（包括程序名本身）
 * @param[in] argv  命令行参数；argv[1] 是里程碑名：m1 | m2 | m3 | m4 | m5test | m5 | m5screen，不写时默认 m5
 * @return 所选里程碑函数的返回值（0 = 成功，1 = 失败）；里程碑名不认识时打印用法并返回 1
 * @note m4、m5screen 输出到 FIFO，要用 run_m4_on_board_with_mac.sh m4 / m5screen 运行（先起 gst 读 FIFO），
 *       直接运行会停在打开 FIFO 那一步。m5test 是自测，不需要输入文件
 */
int main(int argc, char** argv) {
    // argc > 1 才有 argv[1]；没写参数时 argv[1] 是 nullptr，不能直接拿去 strcmp
    const char* milestoneName = argc > 1 ? argv[1] : "m3";
    // strcmp：两个字符串相同时返回 0（不是 true），所以写 == 0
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
    if (strcmp(milestoneName, "m5test") == 0) {
        return runM5SelfTest();
    }
    if (strcmp(milestoneName, "m5") == 0) {
        return runM5MosaicByClock();
    }
    if (strcmp(milestoneName, "m5screen") == 0) {
        return runM5MosaicByClockToFifo();
    }

    LOGE(kTag, "用法：%s m1 | m2 | m3 | m4 | m5test | m5 | m5screen", argv[0]);
    return 1;
}
