// 来源：N7_work/n7_http_flv_hls/claude_reference/第33周_N7_M1M2_FLV和HTTP-FLV/src/source/file_access_unit_source.h
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "source/access_unit_source.h"

class FileAccessUnitSource : public AccessUnitSource {
public:
    bool open(const std::string &requestedFilePath, int requestedFps, bool requestedShouldLoop);

    VideoCodec getCodec() const override { return VideoCodec::H264; }
    const ParameterSets &getParameterSets() const override { return parameterSets; }
    bool isLiveSource() const override { return fps > 0; }
    SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) override;

    int getAccessUnitCountInFile() const { return static_cast<int>(accessUnits.size()); }
    int64_t getReadAccessUnitCount() const { return readCount; }

private:
    std::vector<AccessUnit> accessUnits; // 整个文件一次读进内存拆好（测试文件 30～60 MB）
    ParameterSets parameterSets;
    int fps = 0;
    bool shouldLoop = false;
    size_t nextUnitIndex = 0;
    int64_t readCount = 0;
    int64_t startSteadyTimeUs = 0;
};
