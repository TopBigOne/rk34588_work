#include "app/m2_register_keepalive.h"

#include "app/app_config.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "gb28181/gb_device_session.h"

static const char *const kTag = "M2";

int runM2RegisterKeepalive(const GbDeviceConfig &config) {
    installStopSignalHandlers();
    GbDeviceSession session(config);
    if (!session.start()) {
        return 1;
    }
    while (!isStopRequested() && !session.isAuthFailed()) {
        session.runOnce(kSipReceiveTimeoutMs);
    }
    const bool hasAuthFailed = session.isAuthFailed();
    session.stop();
    LOGI(kTag, "退出：注册成功 %d 次，心跳 200 共 %d 次%s", session.getRegisterSuccessCount(),
         session.getKeepaliveOkCount(), hasAuthFailed ? "，鉴权失败" : "");
    return hasAuthFailed ? 1 : 0;
}
