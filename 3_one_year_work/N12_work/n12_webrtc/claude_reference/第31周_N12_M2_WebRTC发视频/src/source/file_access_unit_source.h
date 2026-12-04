// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/source/file_access_unit_source.h
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "source/access_unit_source.h"

// H.264 裸流文件 → 一帧一帧的 AccessUnit。
// 摄像头拆下来了（见 memory），先用文件当"假摄像头"：按 fps 节流，读到结尾从头再来（文件第一帧是 IDR）
class FileAccessUnitSource : public AccessUnitSource {
public:
    // requestedFps = 0：不节流，读多快给多快（M1 写文件用）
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
