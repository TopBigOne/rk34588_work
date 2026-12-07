// cam_dual_stream_push：摄像头 → MPP 旋转编码主码流 + RGA 缩放后编码子码流 → RTSP 推到 ZLMediaKit
// 设计见 doc/0_设计.md
#include <cstdlib>
#include <cstring>

#include "app/dual_stream_push.h"
#include "app/main_stream_to_file.h"
#include "common/log.h"
#include "common/stop_signal.h"

static const char *const kTag = "Main";

/**
 * @brief 打印用法
 * @param[in] programName  argv[0]
 * @return 无
 */
static void printUsage(const char *programName) {
    LOGE(kTag, "用法：%s push                      推流到 ZLM，Ctrl+C 结束", programName);
    LOGE(kTag, "      %s file <帧数> <输出.h264>   只编主码流写文件（核对旋转）", programName);
}

int main(int argc, char **argv) {
    // Ctrl+C / kill 时只设一个标志，主循环看到后正常收尾（关推流、关编码器、停摄像头），不是直接杀掉
    installStopSignalHandlers();
    if (argc >= 2 && std::strcmp(argv[1], "push") == 0) {
        return runDualStreamPush();
    }
    if (argc >= 4 && std::strcmp(argv[1], "file") == 0) {
        return runMainStreamToFile(std::atoi(argv[2]), argv[3]);
    }
    printUsage(argv[0]);
    return 1;
}
