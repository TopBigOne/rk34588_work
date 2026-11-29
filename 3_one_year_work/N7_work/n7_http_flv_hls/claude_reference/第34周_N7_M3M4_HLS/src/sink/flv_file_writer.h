#pragma once

#include "common/file_ptr.h"
#include "common/video_codec.h"
#include "pipeline/timed_access_unit.h"

class FlvFileWriter {
public:
    bool open(const char *filePath); // 写 FLV 头 + PreviousTagSize0
    bool writeSequenceHeader(const ParameterSets &parameterSets);
    bool writeAccessUnit(const TimedAccessUnit &timedUnit); // tag 时间戳 = ptsUs / 1000（毫秒）
    void close();                                           // 写 end of sequence tag 再关文件

    int getWrittenTagCount() const { return writtenTagCount; }

private:
    bool writeBytes(const std::vector<uint8_t> &bytes);

    FilePtr filePtr;
    uint32_t lastTimestampMs = 0;
    int writtenTagCount = 0;
};
