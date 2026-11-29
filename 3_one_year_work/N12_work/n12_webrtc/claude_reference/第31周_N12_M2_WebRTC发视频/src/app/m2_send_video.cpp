#include "app/m2_send_video.h"

#include <cstdlib>
#include <memory>

#include "app/app_config.h"
#include "app/video_source_factory.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "webrtc/webrtc_live_service.h"

static const char *kTag = "M2";

int runM2SendVideo(const std::vector<std::string> &arguments) {
    LOGI(kTag, "===== M2：WebRTC 发视频 =====");
    VideoSourceOptions sourceOptions;
    WebRtcLiveOptions liveOptions;
    liveOptions.signalingPort = kSignalingPort;
    int runSeconds = 0;
    std::vector<std::string> unusedArguments;
    if (!parseVideoSourceOptions(arguments, sourceOptions, unusedArguments)) {
        return 1;
    }
    for (size_t argIndex = 0; argIndex < unusedArguments.size(); ++argIndex) {
        const std::string &argument = unusedArguments[argIndex];
        if (argument == "--no-pli-idr") {
            liveOptions.shouldForwardPliToSource = false;
        } else if (argument == "--seconds" && argIndex + 1 < unusedArguments.size()) {
            runSeconds = std::atoi(unusedArguments[++argIndex].c_str());
        } else {
            LOGE(kTag, "不认识的参数 %s", argument.c_str());
            return 1;
        }
    }

    // 第 1 步 码流来源（摄像头或文件）
    std::unique_ptr<AccessUnitSource> sourcePtr = createVideoSource(sourceOptions);
    if (!sourcePtr) {
        return 1;
    }

    // 第 2 步 WebRTC 服务：信令线程等网页
    WebRtcLiveService liveService;
    if (!liveService.start(*sourcePtr, liveOptions)) {
        return 1;
    }
    LOGI(kTag, "Mac：adb forward tcp:%u tcp:%u，Chrome 打开 http://localhost:8081/webrtc_viewer.html 点“连接”",
         kSignalingPort, kSignalingPort);

    // 第 3 步 帧循环：取一帧 → 算 PTS → 有浏览器就发
    const int64_t startUs = getSteadyTimeUs();
    int64_t lastStatsUs = startUs;
    int64_t firstCaptureTimeUs = -1;
    while (!isStopRequested() && (runSeconds <= 0 || getSteadyTimeUs() - startUs < int64_t{runSeconds} * 1000000)) {
        AccessUnit accessUnit;
        const SourceReadResult readResult = sourcePtr->readNextAccessUnit(accessUnit);
        if (readResult != SourceReadResult::Ok) {
            LOGE(kTag, "读帧失败或结束");
            break;
        }
        // PTS 用这一帧出来的时间（摄像头：DQBUF 的时刻；文件：节流后读出来的时刻），从 0 开始
        const int64_t frameTimeUs = accessUnit.captureTimeUs > 0 ? accessUnit.captureTimeUs : getSteadyTimeUs();
        if (firstCaptureTimeUs < 0) {
            firstCaptureTimeUs = frameTimeUs;
        }
        liveService.sendAccessUnit(accessUnit, frameTimeUs - firstCaptureTimeUs);
        if (getSteadyTimeUs() - lastStatsUs >= 2000000) {
            liveService.printStats();
            lastStatsUs = getSteadyTimeUs();
        }
    }

    // 第 4 步 先停服务（关会话、停信令线程），再销毁来源：PLI 回调里用到了 source
    liveService.printStats();
    liveService.stop();
    LOGI(kTag, "结束");
    return 0;
}
