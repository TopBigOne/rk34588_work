#include "app/m1_decode_channels.h"
#include "common/log.h"
#include <cstring>
#include <iostream>

static const char* const kTag = "Main";
int main(int argc, char** argv) {
    const char* milestoneName = argc > 1 ? argv[1] : "m1";
    if (strcmp(milestoneName, "m1") == 0) {
        return runM1DecodeChannels();
    }
    LOGE(kTag, "用法：%s m1", argv[0]);
    return 1;
}
