#include "app/m3_three_protocol_latency.h"

#include <cstdlib>
#include <memory>

#include "app/app_config.h"
#include "app/video_source_factory.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "pipeline/rtmp_push_worker.h"
#include "pipeline/timed_access_unit.h"
#include "webrtc/webrtc_live_service.h"

static const char *kTag = "M3";
static constexpr size_t kRtmpQueueCapacity = 30; // 约 1 秒：网络卡住超过 1 秒就丢到下一个关键帧，不让延迟越积越大

int runM3ThreeProtocolLatency(const std::vector<std::string> &arguments) {
    LOGI(kTag, "===== M3：WebRTC + RTMP（+ SRS 转 RTSP）同屏测延迟 =====");
    VideoSourceOptions sourceOptions;
    WebRtcLiveOptions liveOptions;
    liveOptions.signalingPort = kSignalingPort;
    std::string rtmpUrl;
    int runSeconds = 0;
    std::vector<std::string> unusedArguments;
    if (!parseVideoSourceOptions(arguments, sourceOptions, unusedArguments)) {
        return 1;
    }
    for (size_t argIndex = 0; argIndex < unusedArguments.size(); ++argIndex) {
        const std::string &argument = unusedArguments[argIndex];
        const bool hasValue = argIndex + 1 < unusedArguments.size();
        if (argument == "--no-pli-idr") {
            liveOptions.shouldForwardPliToSource = false;
        } else if (argument == "--rtmp-url" && hasValue) {
            rtmpUrl = unusedArguments[++argIndex];
        } else if (argument == "--drop-percent" && hasValue) {
            liveOptions.dropPercent = std::atof(unusedArguments[++argIndex].c_str());
        } else if (argument == "--seconds" && hasValue) {
            runSeconds = std::atoi(unusedArguments[++argIndex].c_str());
        } else {
            LOGE(kTag, "不认识的参数 %s", argument.c_str());
            return 1;
        }
    }

    // 第 1 步 一个码流来源（只编码一次），三种输出共用
    std::unique_ptr<AccessUnitSource> sourcePtr = createVideoSource(sourceOptions);
    if (!sourcePtr) {
        return 1;
    }
    AccessUnitSource *source = sourcePtr.get();

    // 第 2 步 WebRTC
    WebRtcLiveService liveService;
    if (!liveService.start(*source, liveOptions)) {
        return 1;
    }

    // 第 3 步 RTMP 推流线程（推到 SRS；ffplay 拉 RTMP，SRS 同时转出 RTSP）
    std::unique_ptr<RtmpPushWorker> rtmpWorkerPtr;
    if (!rtmpUrl.empty()) {
        rtmpWorkerPtr = std::make_unique<RtmpPushWorker>(rtmpUrl, source->getParameterSets(), kRtmpQueueCapacity,
                                                         [source]() { source->requestKeyFrame(); });
        rtmpWorkerPtr->start();
    } else {
        LOGW(kTag, "没给 --rtmp-url：只出 WebRTC");
    }

    // 第 4 步 帧循环：取一帧 → WebRTC 直接发（不阻塞）→ RTMP 放进队列（推流线程去发）
    const int64_t startUs = getSteadyTimeUs();
    int64_t lastStatsUs = startUs;
    int64_t firstFrameTimeUs = -1;
    while (!isStopRequested() && (runSeconds <= 0 || getSteadyTimeUs() - startUs < int64_t{runSeconds} * 1000000)) {
        auto timedUnitPtr = std::make_shared<TimedAccessUnit>();
        if (source->readNextAccessUnit(timedUnitPtr->accessUnit) != SourceReadResult::Ok) {
            LOGE(kTag, "读帧失败或结束");
            break;
        }
        const AccessUnit &accessUnit = timedUnitPtr->accessUnit;
        const int64_t frameTimeUs = accessUnit.captureTimeUs > 0 ? accessUnit.captureTimeUs : getSteadyTimeUs();
        if (firstFrameTimeUs < 0) {
            firstFrameTimeUs = frameTimeUs;
        }
        timedUnitPtr->ptsUs = frameTimeUs - firstFrameTimeUs;
        timedUnitPtr->boardWallClockMs = getUnixTimeMs();
        liveService.sendAccessUnit(accessUnit, timedUnitPtr->ptsUs);
        if (rtmpWorkerPtr) {
            rtmpWorkerPtr->pushAccessUnit(timedUnitPtr);
        }
        if (getSteadyTimeUs() - lastStatsUs >= 2000000) {
            liveService.printStats();
            if (rtmpWorkerPtr) {
                LOGI(kTag, "RTMP：%s，已推 %lld 帧，队列满丢 %lld 帧，连接 %lld 次",
                     rtmpWorkerPtr->isConnected() ? "已连上" : "没连上",
                     static_cast<long long>(rtmpWorkerPtr->getSentFrameCount()),
                     static_cast<long long>(rtmpWorkerPtr->getQueueDroppedCount()),
                     static_cast<long long>(rtmpWorkerPtr->getConnectCount()));
            }
            lastStatsUs = getSteadyTimeUs();
        }
    }

    // 第 5 步 先停两个输出（它们的回调里用到了 source），再销毁 source
    liveService.printStats();
    if (rtmpWorkerPtr) {
        rtmpWorkerPtr->stop();
    }
    liveService.stop();
    LOGI(kTag, "结束");
    return 0;
}
