// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/source/file_access_unit_source.cpp
#include "source/file_access_unit_source.h"

#include "common/file_ptr.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "source/h264_nal_utils.h"

static const char *const kTag = "FileSource";

namespace {

bool readWholeFile(const std::string &filePath, std::vector<uint8_t> &outputBytes) {
    FilePtr filePtr(fopen(filePath.c_str(), "rb"));
    if (!filePtr) {
        return false;
    }
    fseek(filePtr.get(), 0, SEEK_END);
    const long fileSizeBytes = ftell(filePtr.get());
    fseek(filePtr.get(), 0, SEEK_SET);
    if (fileSizeBytes <= 0) {
        return false;
    }
    outputBytes.resize(static_cast<size_t>(fileSizeBytes));
    return fread(outputBytes.data(), 1, outputBytes.size(), filePtr.get()) == outputBytes.size();
}

} // namespace

bool FileAccessUnitSource::open(const std::string &requestedFilePath, int requestedFps, bool requestedShouldLoop) {
    fps = requestedFps;
    shouldLoop = requestedShouldLoop;
    std::vector<uint8_t> fileBytes;
    if (!readWholeFile(requestedFilePath, fileBytes)) {
        LOGE(kTag, "读不了 %s", requestedFilePath.c_str());
        return false;
    }

    // 分帧：遇到"新一帧的第一个 slice"，或者 slice 之后又出现 SEI/SPS/PPS/AUD，就是新的一帧开始了
    AccessUnit currentUnit;
    bool hasSliceInCurrentUnit = false;
    auto finishCurrentUnit = [&]() {
        if (hasSliceInCurrentUnit) {
            accessUnits.push_back(std::move(currentUnit));
        }
        currentUnit = AccessUnit();
        hasSliceInCurrentUnit = false;
    };
    for (const NalUnitView &nalView : splitAnnexBNalUnits(fileBytes.data(), fileBytes.size())) {
        const int nalType = getH264NalType(nalView.data);
        const bool isSlice = isH264SliceNal(nalType);
        const bool startsNewUnit = isSlice ? isFirstSliceOfPicture(nalView.data, nalView.sizeBytes)
                                           : (nalType == h264_nal_type::kSei || nalType == h264_nal_type::kSps ||
                                              nalType == h264_nal_type::kPps ||
                                              nalType == h264_nal_type::kAccessUnitDelimiter);
        if (startsNewUnit && hasSliceInCurrentUnit) {
            finishCurrentUnit();
        }
        std::vector<uint8_t> nalBytes(nalView.data, nalView.data + nalView.sizeBytes);
        if (nalType == h264_nal_type::kSps && parameterSets.sps.empty()) {
            parameterSets.sps = nalBytes;
        } else if (nalType == h264_nal_type::kPps && parameterSets.pps.empty()) {
            parameterSets.pps = nalBytes;
        }
        if (nalType == h264_nal_type::kAccessUnitDelimiter) {
            continue; // AUD 不留：TS 封装时自己补，FLV 不需要
        }
        currentUnit.isKeyFrame = currentUnit.isKeyFrame || nalType == h264_nal_type::kIdrSlice;
        currentUnit.nalUnits.push_back(std::move(nalBytes));
        hasSliceInCurrentUnit = hasSliceInCurrentUnit || isSlice;
    }
    finishCurrentUnit();

    if (accessUnits.empty() || parameterSets.sps.empty() || parameterSets.pps.empty()) {
        LOGE(kTag, "%s 里没找到帧或 SPS/PPS（帧 %zu）", requestedFilePath.c_str(), accessUnits.size());
        return false;
    }
    if (!accessUnits.front().isKeyFrame) {
        LOGW(kTag, "%s 第一帧不是 IDR，循环播放时接头处会花屏", requestedFilePath.c_str());
    }
    int keyFrameCount = 0;
    for (const AccessUnit &unit : accessUnits) {
        keyFrameCount += unit.isKeyFrame ? 1 : 0;
    }
    LOGI(kTag, "%s：%zu 帧，%d 个 IDR，SPS %zu 字节，PPS %zu 字节，节流 %d fps，%s", requestedFilePath.c_str(),
         accessUnits.size(), keyFrameCount, parameterSets.sps.size(), parameterSets.pps.size(), fps,
         shouldLoop ? "循环" : "不循环");
    return true;
}

SourceReadResult FileAccessUnitSource::readNextAccessUnit(AccessUnit &outputUnit) {
    if (nextUnitIndex >= accessUnits.size()) {
        if (!shouldLoop) {
            return SourceReadResult::EndOfStream;
        }
        nextUnitIndex = 0;
    }
    if (fps > 0) {
        // 按"第几帧该在什么时候出来"睡，而不是每帧固定睡 33 ms：后者会把每次的误差累加起来
        if (readCount == 0) {
            startSteadyTimeUs = getSteadyTimeUs();
        }
        const int64_t dueTimeUs = startSteadyTimeUs + readCount * 1000000 / fps;
        sleepForUs(dueTimeUs - getSteadyTimeUs());
    }
    outputUnit = accessUnits[nextUnitIndex];
    ++nextUnitIndex;
    ++readCount;
    return SourceReadResult::Ok;
}
