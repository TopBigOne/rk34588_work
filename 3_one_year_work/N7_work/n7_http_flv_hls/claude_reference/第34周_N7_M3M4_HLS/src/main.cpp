#include <cstdlib>
#include <cstring>
#include <string>

#include "app/app_config.h"
#include "app/m1_write_flv_file.h"
#include "app/m2_http_flv_live.h"
#include "app/m3_http_flv_and_hls.h"
#include "common/log.h"
#include "common/stop_signal.h"

static const char *const kTag = "Main";

static const char *getArgOrDefault(int argc, char **argv, int argIndex, const char *defaultValue) {
    return argc > argIndex ? argv[argIndex] : defaultValue;
}

// 用法：n7_http_flv_hls m1 [输入.h264] [输出.flv] [帧数]
//       n7_http_flv_hls m2 [输入.h264] [网页目录] [运行秒数，0 = 一直跑]
//       n7_http_flv_hls m3 [输入.h264] [网页目录] [运行秒数] [分片毫秒] [HLS 目录]
int main(int argc, char **argv) {
    installStopSignalHandlers();
    const char *milestoneName = getArgOrDefault(argc, argv, 1, "");
    if (std::strcmp(milestoneName, "m1") == 0) {
        return runM1WriteFlvFile(getArgOrDefault(argc, argv, 2, kDefaultInputFilePath),
                                 getArgOrDefault(argc, argv, 3, kDefaultM1OutputFilePath),
                                 argc > 4 ? std::atoi(argv[4]) : kDefaultM1FrameCount);
    }
    if (std::strcmp(milestoneName, "m2") == 0) {
        return runM2HttpFlvLive(getArgOrDefault(argc, argv, 2, kDefaultInputFilePath),
                                getArgOrDefault(argc, argv, 3, kDefaultWebRootDir), argc > 4 ? std::atoi(argv[4]) : 0);
    }
    if (std::strcmp(milestoneName, "m3") == 0) {
        return runM3HttpFlvAndHls(getArgOrDefault(argc, argv, 2, kDefaultInputFilePath),
                                  getArgOrDefault(argc, argv, 3, kDefaultWebRootDir), argc > 4 ? std::atoi(argv[4]) : 0,
                                  argc > 5 ? std::atoi(argv[5]) : kDefaultHlsSegmentDurationMs,
                                  getArgOrDefault(argc, argv, 6, kDefaultHlsOutputDir));
    }
    LOGE(kTag, "用法：%s m1 [输入.h264] [输出.flv] [帧数] | m2 [输入.h264] [网页目录] [运行秒数] | "
               "m3 [输入.h264] [网页目录] [运行秒数] [分片毫秒] [HLS 目录]",
         argv[0]);
    return 1;
}
