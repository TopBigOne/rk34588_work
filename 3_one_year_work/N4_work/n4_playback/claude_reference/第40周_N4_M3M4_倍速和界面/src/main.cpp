#include <cstdlib>
#include <cstring>
#include <string>

#include "app/app_config.h"
#include "app/m1_seek_to_time.h"
#include "app/m2_play_across_segments.h"
#include "app/m3_trick_play.h"
#include "app/m4_playback_ui.h"
#include "common/time_text.h"
#include "common/log.h"

static const char *const kTag = "Main";

static std::string getDefaultDatabasePath() { return std::string(kRecordRootDir) + "/" + kRecordIndexFileName; }

// 用法：n4_playback list [通道] [数据库]
//       n4_playback m1 selftest
//       n4_playback m1 通道 时间|random [数据库]       时间："2027-08-16 14:05:30" 或 Unix 毫秒
//       n4_playback m2 通道 开始时间 [最多秒] [数据库]
//       n4_playback m3 通道 开始时间 倍速 [录像秒数] [RGA 1/0] [IMMEDIATE_OUT 1/0] [数据库]
//       n4_playback ui [通道] [开始时间] [数据库]
int main(int argc, char **argv) {
    const char *milestoneName = argc > 1 ? argv[1] : "";
    if (std::strcmp(milestoneName, "list") == 0) {
        const int channelIndex = argc > 2 ? std::atoi(argv[2]) : kDefaultChannelIndex;
        return runListRecordings(argc > 3 ? argv[3] : getDefaultDatabasePath(), channelIndex);
    }
    if (std::strcmp(milestoneName, "m1") == 0 && argc > 2 && std::strcmp(argv[2], "selftest") == 0) {
        return runM1Selftest();
    }
    if (std::strcmp(milestoneName, "m1") == 0 && argc > 3) {
        return runM1SeekToTime(argc > 4 ? argv[4] : getDefaultDatabasePath(), std::atoi(argv[2]), argv[3]);
    }
    if (std::strcmp(milestoneName, "m2") == 0 && argc > 3) {
        const int maxDurationSeconds = argc > 4 ? std::atoi(argv[4]) : kM2MaxDurationSeconds;
        return runM2PlayAcrossSegments(argc > 5 ? argv[5] : getDefaultDatabasePath(), std::atoi(argv[2]), argv[3],
                                       maxDurationSeconds);
    }
    if (std::strcmp(milestoneName, "m3") == 0 && argc > 4) {
        const int recordingSeconds = argc > 5 ? std::atoi(argv[5]) : kM3RecordingSeconds;
        const bool shouldConvertByRga = argc > 6 ? std::atoi(argv[6]) != 0 : true;
        const bool shouldUseImmediateOutput = argc > 7 ? std::atoi(argv[7]) != 0 : false;
        return runM3TrickPlay(argc > 8 ? argv[8] : getDefaultDatabasePath(), std::atoi(argv[2]), argv[3],
                              std::atof(argv[4]), recordingSeconds, shouldConvertByRga, shouldUseImmediateOutput);
    }
    if (std::strcmp(milestoneName, "ui") == 0) {
        const int channelIndex = argc > 2 ? std::atoi(argv[2]) : kDefaultChannelIndex;
        const int64_t startTimeMs = argc > 3 ? parseLocalTimeTextToMs(argv[3]) : -1;
        return runM4PlaybackUi(argc, argv, argc > 4 ? argv[4] : getDefaultDatabasePath(), channelIndex, startTimeMs);
    }
    LOGE(kTag, "用法：%s list [通道] [数据库] | m1 selftest | m1 通道 时间|random [数据库] | m2 通道 开始时间 [最多秒] [数据库]"
               " | m3 通道 开始时间 倍速 [录像秒数] [RGA 1/0] [IMMEDIATE_OUT 1/0] [数据库] | ui [通道] [开始时间] [数据库]",
         argv[0]);
    return 1;
}
