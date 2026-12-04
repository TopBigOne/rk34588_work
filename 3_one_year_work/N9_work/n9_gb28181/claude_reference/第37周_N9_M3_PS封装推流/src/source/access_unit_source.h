// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/source/access_unit_source.h
#pragma once

#include <cstdint>
#include <vector>

#include "common/video_codec.h"

struct AccessUnit {                             // 一帧：同一个时间戳的所有 NAL
    std::vector<std::vector<uint8_t>> nalUnits; // 不带起始码
    bool isKeyFrame = false;
    int64_t captureTimeUs = 0;                  // 摄像头源用；文件源为 0
};

enum class SourceReadResult { Ok, EndOfStream, Error };

class AccessUnitSource {
public:
    virtual ~AccessUnitSource() = default;
    virtual VideoCodec getCodec() const = 0;
    virtual const ParameterSets &getParameterSets() const = 0;
    virtual bool isLiveSource() const = 0;
    virtual SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) = 0;
};
