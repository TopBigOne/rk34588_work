//
// Created by DEV on 2026/11/26.
//
#pragma once

#include "common/log.h"
#include "common/mpp_utils.h"
#include "decoder/mpp_decoder.h"
#include "source/stream_file_reader.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

enum class ReadFrameResult { Frame, EndOfStream, Error };

class DecodeStage {
public:
    bool open(const char* streamPath, MppCodingType codingType, const char* logName);

    void setPtsFrameRate(int framePerSecond) {
        ptsFrameRate = framePerSecond;
    }

    ReadFrameResult readNextFrame(MppFramePtr& frame);

    int getDecodedFrameCount() const {
        return decodedFrameCount;
    }

    int getErrorFrameCount() const {
        return errorFrameCount;
    }

    int64_t getInputBytes() const {
        return reader.getReadBytes();
    }

private:
    std::string logName;
    StreamFileReader reader;
    MppDecoder decoder;
    std::vector<uint8_t> pendingChunk;
    bool hasPendingChunk  = false;
    bool isInputEos       = false;
    bool isOutputEos      = false;
    int decodedFrameCount = 0;
    int errorFrameCount   = 0;
    int ptsFrameRate      = 0; // 按照这个帧率打时间戳
};
