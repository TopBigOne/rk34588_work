#include "app/app_config.h"
#include "app/command_line.h"
#include "app/m1_signaling_only.h"
#include "app/m2_h264_file_stream.h"
#include "app/m3_single_client_stream.h"
#include "app/m4_multi_client_stream.h"
#include "common/log.h"

static const char *const kTag = "Main";

/**
 * @brief 程序入口：解析命令行，按里程碑分发
 * @param[in] argc  参数个数（包括程序名）
 * @param[in] argv  见 app/command_line.h 的用法；不写里程碑默认 "m4"
 * @return 0 = 正常退出；1 = 失败或参数不认识
 * @note main 只做分发，不放业务逻辑。m1～m3 只认位置参数，开关（--loop、--port、故障注入）只在 m4 起作用
 */
int main(int argc, char **argv) {
    CommandLineOptions options;
    if (!parseCommandLine(argc, argv, options)) {
        return 1;
    }
    const char *filePath = options.filePath.empty() ? nullptr : options.filePath.c_str();
    if (options.milestoneName == "m1") {
        return runM1SignalingOnly(filePath != nullptr ? filePath : kDefaultH264FilePath);
    }
    if (options.milestoneName == "m2") {
        return runM2H264FileStream(filePath != nullptr ? filePath : kDefaultH264FilePath);
    }
    if (options.milestoneName == "m3") {
        // m3 沿用第 05 周的 argv 解析
        return runM3SingleClientStream(argc, argv);
    }
    if (options.milestoneName == "m4") {
        return runM4MultiClientStream(options);
    }
    LOGE(kTag, "不认识的里程碑：%s（m1 | m2 | m3 | m4）", options.milestoneName.c_str());
    return 1;
}
