#include "app/m1_decode_channels.h"
#include "app/m2_compose_mosaic.h"
#include "app/m3_encode_mosaic.h"
#include "common/log.h"
#include <cstring>
#include <iostream>

static const char* const kTag = "Main";
int main(int argc, char** argv) {
    const char* milestoneName = argc > 1 ? argv[1] : "m3";
    if (strcmp(milestoneName, "m1") == 0) {
        return runM1DecodeChannels();
    }
    if (strcmp(milestoneName, "m2") == 0) {
        return runM2ComposeMosaic();
    }
    if (strcmp(milestoneName, "m3") == 0) {
        return runM3EncodeMosaic();
    }

    LOGE(kTag, "用法：%s m1 | m2 | m3 | m4 | m5test | m5 | m5screen", argv[0]);
    return 1;
}
