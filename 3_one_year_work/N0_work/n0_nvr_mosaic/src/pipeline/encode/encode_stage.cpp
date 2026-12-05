//
// Created by DEV on 2026/12/5.
//

#pragma once
#include "common/nv12_picture.h"
#include "encoder/mpp_encoder.h"
#include "sink//stream_file_writer.h"
#include <cstdint>


class EncodeStage {

private:
    static  constexpr int kDrainTryCount = 30;
    StreamFileWriter writer;
    mpp_encoder


};
