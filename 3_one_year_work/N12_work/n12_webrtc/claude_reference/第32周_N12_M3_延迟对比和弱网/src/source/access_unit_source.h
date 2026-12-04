// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/source/access_unit_source.h
// 签名按 3_one_year_work/0_跨阶段接口.md 第 2 节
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
    // N12 加：接收端要关键帧（PLI）时调用，任何线程都能调。摄像头源让下一帧编成 IDR；文件源做不到，默认什么都不做
    virtual void requestKeyFrame() {}
};
