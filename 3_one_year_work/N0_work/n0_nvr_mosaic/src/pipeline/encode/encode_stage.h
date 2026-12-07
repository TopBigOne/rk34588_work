//
// Created by DEV on 2026/12/5.
//

#pragma once
#include "common/nv12_picture.h"
#include "encoder/mpp_encoder.h"
#include "sink/stream_file_writer.h"
#include <cstdint>


class EncodeStage {

public:
    bool open(const EncoderConfig &config, const char* outputPath);
    bool encodePicture(const Nv12Picture& picture);
    bool drainEncoder();
    int getEncodedFrameCount() const {
        return encodedFrameCount;
    }
    int64_t getOutputBytes() const{
        return writer.getWrittenBytes();
    }

private:
    static constexpr int kDrainTryCount = 30;
    StreamFileWriter writer;
    MppEncoder encoder;
    EncodedPacket encodedPacket;
    int encodedFrameCount = 0;
};
