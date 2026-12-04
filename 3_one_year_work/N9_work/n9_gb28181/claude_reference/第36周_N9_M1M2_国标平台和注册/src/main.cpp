#include <cstring>
#include <string>

#include "app/app_config.h"
#include "app/m2_register_keepalive.h"
#include "common/log.h"
#include "common/text_utils.h"

static const char *const kTag = "Main";

// 用法：n9_gb28181 m2 平台IP [平台SIP端口] [密码] [-v]
//       -v：把收发的 SIP 报文全文打出来
int main(int argc, char **argv) {
    const char *milestoneName = argc > 1 ? argv[1] : "";
    bool shouldLogSipText = false;
    int positionalCount = 0;
    const char *positionalArgs[8] = {};
    for (int argIndex = 2; argIndex < argc; ++argIndex) {
        if (std::strcmp(argv[argIndex], "-v") == 0) {
            shouldLogSipText = true;
        } else if (positionalCount < 8) {
            positionalArgs[positionalCount++] = argv[argIndex];
        }
    }

    if (std::strcmp(milestoneName, "m2") == 0 && positionalCount >= 1) {
        int platformPort = kPlatformSipPort;
        if (positionalCount >= 2 && !parseIntText(positionalArgs[1], platformPort)) {
            LOGE(kTag, "端口不对：%s", positionalArgs[1]);
            return 1;
        }
        const std::string password = positionalCount >= 3 ? positionalArgs[2] : kSipPassword;
        GbDeviceConfig config = makeDefaultDeviceConfig(positionalArgs[0], platformPort, password);
        config.shouldLogSipText = shouldLogSipText;
        return runM2RegisterKeepalive(config);
    }
    LOGE(kTag, "用法：%s m2 平台IP [平台SIP端口] [密码] [-v]", argv[0]);
    return 1;
}
