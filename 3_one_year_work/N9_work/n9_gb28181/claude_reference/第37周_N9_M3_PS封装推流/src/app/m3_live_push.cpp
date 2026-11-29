#include "app/m3_live_push.h"

#include <memory>

#include "app/app_config.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "gb28181/gb_device_session.h"
#include "pipeline/media_push_session.h"
#include "source/file_access_unit_source.h"

static const char *const kTag = "M3";

namespace {

std::unique_ptr<AccessUnitSource> openLoopingFileSource(const std::string &inputPath) {
    auto sourcePtr = std::make_unique<FileAccessUnitSource>();
    if (!sourcePtr->open(inputPath, kSourceFps, true)) {
        return nullptr;
    }
    return sourcePtr;
}

} // namespace

int runM3LivePush(const GbDeviceConfig &config, const std::string &inputPath) {
    installStopSignalHandlers();
    GbDeviceSession session(config);
    // 每次点播重新打开文件：每次都从第一个 IDR 开始推，平台马上能出画面
    session.setSourceFactory([inputPath] { return openLoopingFileSource(inputPath); });
    if (!session.start()) {
        return 1;
    }
    while (!isStopRequested() && !session.isAuthFailed()) {
        session.runOnce(kSipReceiveTimeoutMs);
    }
    const bool hasAuthFailed = session.isAuthFailed();
    session.stop();
    LOGI(kTag, "退出：注册成功 %d 次，心跳 200 共 %d 次，推流 %d 次%s", session.getRegisterSuccessCount(),
         session.getKeepaliveOkCount(), session.getPushStartCount(), hasAuthFailed ? "，鉴权失败" : "");
    return hasAuthFailed ? 1 : 0;
}

int runM3DirectRtpPush(const std::string &receiverIp, int receiverPort, const std::string &inputPath,
                       int durationSeconds) {
    installStopSignalHandlers();
    std::unique_ptr<AccessUnitSource> sourcePtr = openLoopingFileSource(inputPath);
    if (!sourcePtr) {
        return 1;
    }
    MediaPushTarget target;
    target.receiverIp = receiverIp;
    target.receiverPort = receiverPort;
    target.ssrc = 100000001;
    target.localRtpPort = kLocalRtpPort;
    target.fps = kSourceFps;
    MediaPushSession pushSession(std::move(sourcePtr), target);
    if (!pushSession.start()) {
        return 1;
    }
    const int64_t deadlineUs = getSteadyTimeUs() + durationSeconds * 1000000LL;
    while (!isStopRequested() && pushSession.isRunning() && getSteadyTimeUs() < deadlineUs) {
        sleepForUs(100000);
    }
    pushSession.stop();
    return 0;
}
