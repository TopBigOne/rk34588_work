#include <cstring> // strcmp

#include "app/app_config.h"
#include "app/m1_signaling_only.h"
#include "app/m2_h264_file_stream.h"
#include "app/m3_single_client_stream.h"
#include "common/log.h"

static const char *const kTag = "Main";

/**
 * @brief 程序入口：按第一个参数选择跑哪个里程碑
 * @param[in] argc 参数个数（包括程序名）
 * @param[in] argv argv[1] = 里程碑名字（"m1" / "m2" / "m3"，不写默认 "m3"）；后面的参数见下面打印的用法
 * @return 0 = 正常退出；1 = 失败或参数不认识
 * @note main 只做分发，不放业务逻辑
 */
int main(int argc, char **argv) {
    const char *milestoneName = argc > 1 ? argv[1] : "m3";
    if (strcmp(milestoneName, "m1") == 0) {
        return runM1SignalingOnly(argc > 2 ? argv[2] : kDefaultH264FilePath);
    }
    if (strcmp(milestoneName, "m2") == 0) {
        return runM2H264FileStream(argc > 2 ? argv[2] : kDefaultH264FilePath);
    }
    if (strcmp(milestoneName, "m3") == 0) {
        return runM3SingleClientStream(argc, argv); // m3 后面还有“file / camera”等参数，整个 argv 交给它解析
    }
    LOGE(kTag, "用法：%s m1 [H.264 文件] | m2 [H.264 文件] | m3 file [文件] [--loop] | m3 camera [h264|h265]",
         argv[0]);
    return 1;
}
