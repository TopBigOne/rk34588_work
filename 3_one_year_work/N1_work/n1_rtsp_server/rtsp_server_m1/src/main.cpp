#include <cstring> // strcmp

#include "app/app_config.h"
#include "app/m1_signaling_only.h"
#include "common/log.h"

static const char *const kTag = "Main";
int main(int argc, char **argv) {
    const char *milestoneName = argc > 1 ? argv[1] : "m1";
    const char *filePath = argc > 2 ? argv[2] : kDefaultH264FilePath;
    if (strcmp(milestoneName, "m1") == 0) {
        return runM1SignalingOnly(filePath);
    }
    LOGE(kTag, "用法：%s m1 [H.264 文件路径]", argv[0]);
    return 1;
}
