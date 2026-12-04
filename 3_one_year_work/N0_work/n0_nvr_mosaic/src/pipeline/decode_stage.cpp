//
// Created by DEV on 2026/11/26.
//

#include "decode_stage.h"

#include <unistd.h>

static const char* const kTag = "DecodeStage";
bool DecodeStage::open(const char* streamPath, MppCodingType codingType, const char* _logName) {
    this->logName = _logName;
    return reader.open(streamPath) && decoder.init(codingType, _logName);
}

ReadFrameResult DecodeStage::readNextFrame(MppFramePtr& decodedFramePtr) {
    while (true) {
        if (isOutputEos) {
            return ReadFrameResult::EndOfStream;
        }

        MppFramePtr outputFramePtr;
        // step 1:
        auto frameResult = decoder.getFrame(outputFramePtr);
        // step 1-1:
        if (frameResult == GetFrameResult::Error) {
            return ReadFrameResult::Error;
        }
        // step 1-2:
        if (frameResult == GetFrameResult::Frame) {
            auto rawFrame = outputFramePtr.get();
            if (mpp_frame_get_eos(rawFrame)) {
                isOutputEos = true;
            }
            RK_U32 errorInfo   = mpp_frame_get_errinfo(rawFrame);
            RK_U32 discardFlag = mpp_frame_get_discard(rawFrame);
            if (errorInfo || discardFlag) {
                errorFrameCount++;
                LOGW(kTag, "[%s] 跳过错误帧：errinfo 0x%x，discard %u", logName.c_str(), errorInfo, discardFlag);
                continue;
            }
            if (mpp_frame_get_buffer(rawFrame)) {
                decodedFrameCount++;
                decodedFramePtr = std::move(outputFramePtr);
                return ReadFrameResult::Frame;
            }
        }

        // step 2:
        if (!hasPendingChunk && !isInputEos) {
            bool isLastChunk = false;
            if (!reader.readChunk(pendingChunk, isLastChunk)) {
                return ReadFrameResult::Error;
            }
            hasPendingChunk = true;
            isInputEos      = isLastChunk;
        }

        // step 3:送进解码器
        if (hasPendingChunk) {
            auto feedResult = decoder.feed(pendingChunk.data(), pendingChunk.size(), isInputEos);
            if (feedResult == FeedResult::Error) {
                return ReadFrameResult::Error;
            }

            if (feedResult == FeedResult::Sent) {
                hasPendingChunk = false;
                continue;
            }
        }
        usleep(1000); // 1000 微秒 = 1 ms。码流都送完了、帧还没出来时，也在这里等
    }
}
