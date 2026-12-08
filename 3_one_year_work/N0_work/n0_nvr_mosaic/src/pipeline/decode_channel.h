//
// Created by DEV on 2026/12/4.
//
#pragma once
#include "pipeline/decode_stage.h"
#include "pipeline/frame_queue.h"
#include <cstddef>
#include <string>
class DecodeChannel {
public:
    /**
     *  构造一路来通道
     * @param requestedChannelIndex
     * @param queueCapacity
     */
    DecodeChannel(int requestedChannelIndex, size_t queueCapacity);
    /**
     * 打开码流文件，初始化这一路的解码器
     * @param streamPath
     * @param codingType
     * @return
     */
    bool open(const char* streamPath, MppCodingType codingType);

    /**
     *  给这一路帧，按帧率打时间戳
     * @param framePerSecond
     */
    void setPtsFrameRate(int framePerSecond) {
        decodeStage.setPtsFrameRate(framePerSecond);
    }

    /**
     * 人为制造一次卡顿
     * @param stallAtFrameIndex 第几帧之前开始停，
     * @param stallDurationMs 停多久，单位是毫秒
     */
    void setDecodeStall(int stallAtFrameIndex, int stallDurationMs) {
        decodeStallAtFrameIndex = stallAtFrameIndex;
        decodeStallDurationMs   = stallDurationMs;
    }
    void runDecodeLoop();

    /**
     * 这一路帧队列
     * @return
     */
    FrameQueue& getFrameQueue() {
        return frameQueue;
    }
    const DecodeStage& getDecodeStage() const {
        return decodeStage;
    }

    int getChannelIndex() const {
        return channelIndex;
    }

    bool isDecodeLoopOk() const {
        return isDecodeOk;
    }

    void setDecodeStatus(const bool reqIsDecodeOk) {
        this->isDecodeOk = reqIsDecodeOk;
    }


private:
    const int channelIndex;
    std::string logName;
    DecodeStage decodeStage;
    FrameQueue frameQueue;
    bool isDecodeOk             = false;
    int decodeStallAtFrameIndex = -1; // 第几帧之前，人为停顿；-1：不停
    int decodeStallDurationMs   = 0; // 停多久，单位毫秒
};
