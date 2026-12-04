#pragma once

#include <cstddef>
#include <cstdint>

#include "common/file_ptr.h"

// 一个编码包一行
struct FrameStat {
    int frameIndex = 0;        // 第几帧（从 0 数）
    size_t sizeBytes = 0;      // 这一帧编出来多少字节
    bool isKeyFrame = false;   // 是不是 I 帧
    int averageQp = -1;        // 平均 QP；编码器没给就是 -1
    int64_t encodeDurationUs = 0; // encode 调用前后的时间差
    bool isUsingLongTermRef = false; // smart GOP 的虚拟 I 帧
};

// CSV 表头：frameIndex,sizeBytes,isKeyFrame,averageQp,encodeDurationUs,isUsingLongTermRef
class FrameStatsWriter {
public:
    bool open(const char *requestedPath);
    bool writeFrameStat(const FrameStat &frameStat);
    bool isOpen() const { return filePtr != nullptr; }

private:
    FilePtr filePtr;
};
