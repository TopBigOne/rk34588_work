#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "common/file_ptr.h"

// 逐帧读原始 NV12 文件（文件里每行正好 width 字节，Y 平面 height 行，UV 平面 height/2 行）。
// 思路来自 1_base_work/day1_yuv2h264/src/source/read_yuv.cpp：拷进编码器 buffer 时按 horStride、verStride 排。
// 读到文件末尾时，没读够 loopCount 遍就从头再读。
// 不 include MPP：调用方把 mpp_buffer_get_ptr() 的地址传进来，Mac 上也能测
class YuvFileReader {
public:
    bool open(const char *requestedPath, int requestedWidth, int requestedHeight, int requestedLoopCount);

    // 读一帧，按 stride 拷进 destination：Y 在 destination，UV 在 destination + horStride * verStride。
    // 全部读完（所有遍数）时 isEndOfInput = true，返回 true；读文件出错返回 false
    bool readNextFrame(uint8_t *destination, int destinationHorStride, int destinationVerStride, bool &isEndOfInput);

    // 读一帧，原样（紧凑排布，width × height × 3/2 字节）放进 packedFrame。x264 用
    bool readNextPackedFrame(std::vector<uint8_t> &packedFrame, bool &isEndOfInput);

    int getReadFrameCount() const { return readFrameCount; }
    int getFrameCountPerLoop() const { return frameCountPerLoop; }
    size_t getFrameSizeBytes() const { return frameSizeBytes; }

private:
    bool readPackedFrameFromFile(uint8_t *packedDestination, bool &isEndOfInput);

    FilePtr filePtr;
    int width = 0;
    int height = 0;
    int loopCount = 1;
    int finishedLoopCount = 0;
    int frameCountPerLoop = 0;
    int readFrameCount = 0;
    size_t frameSizeBytes = 0;
    std::vector<uint8_t> packedFrameScratch; // readNextFrame 先读到这里，再按 stride 拷
};
