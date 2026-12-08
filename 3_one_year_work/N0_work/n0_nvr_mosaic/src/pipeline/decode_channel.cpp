//
// Created by DEV on 2026/12/4.
//
#include "pipeline/decode_channel.h"

#include <common/log.h>
#include <unistd.h>
#include <utility>

DecodeChannel::DecodeChannel(int requestedChannelIndex, size_t queueCapacity)
    : channelIndex(requestedChannelIndex), logName("ch" + std::to_string(requestedChannelIndex)),
      frameQueue(queueCapacity) {}

bool DecodeChannel::open(const char* streamPath, MppCodingType codingType) {
    return decodeStage.open(streamPath, codingType, logName.c_str());
}

void DecodeChannel::runDecodeLoop() {
    while (true) {
        // step 1:
        MppFramePtr framePtr;
        auto readNextFrameResult = decodeStage.readNextFrame(framePtr);
        if (readNextFrameResult == ReadFrameResult::EndOfStream) {
            frameQueue.closeInput();
            setDecodeStatus(true);

            return;
        }
        // step 2:
        if (readNextFrameResult == ReadFrameResult::Error) {
            frameQueue.abort();
            setDecodeStatus(false);

            return;
        }
        if (decodeStallAtFrameIndex >= 0 && decodeStage.getDecodedFrameCount() - 1 == decodeStallAtFrameIndex) {
            LOGI(logName.c_str(), "人为停顿 %d ms（第 %d 帧之前）", decodeStallDurationMs, decodeStallAtFrameIndex);
            usleep(static_cast<useconds_t>(decodeStallDurationMs) * 1000); // usleep 的单位是微秒
        }
        // step 3: 放进队列
        if (!frameQueue.push(std::move(framePtr))) {
            setDecodeStatus(false);
            return;
        }
    }
}
