#include "source/file_access_unit_source.h"

#include <cstring>
#include <string>

#include "common/file_utils.h"
#include "common/log.h"
#include "media/annexb_nal_splitter.h"
#include "media/nal_unit.h"

static const char *const kTag = "FileSource";

VideoCodec guessVideoCodecFromFileName(const char *filePath) {
    const char *extension = strrchr(filePath, '.');
    if (extension != nullptr &&
        (strcmp(extension, ".h265") == 0 || strcmp(extension, ".265") == 0 || strcmp(extension, ".hevc") == 0)) {
        return VideoCodec::H265;
    }
    return VideoCodec::H264;
}

bool FileAccessUnitSource::open(const char *filePath, VideoCodec requestedCodec, bool requestedShouldLoop) {
    codec = requestedCodec;
    shouldLoop = requestedShouldLoop;
    // 文件内容只在这个函数里用：NAL 都拷进了 AccessUnit，函数返回后释放
    std::vector<uint8_t> fileBytes;
    if (!readFileIntoMemory(filePath, 0, fileBytes)) {
        return false;
    }
    std::vector<NalView> nals;
    splitAnnexBNals(fileBytes.data(), fileBytes.size(), nals);
    groupNalsIntoAccessUnits(codec, nals, accessUnits);
    if (!findParameterSets(codec, fileBytes.data(), fileBytes.size(), parameterSets)) {
        LOGE(kTag, "%s 里找不到参数集（%s）", filePath, getVideoCodecName(codec));
        return false;
    }
    int keyFrameCount = 0;
    for (const AccessUnit &accessUnit: accessUnits) {
        keyFrameCount += accessUnit.isKeyFrame ? 1 : 0;
    }
    LOGI(kTag, "%s（%s）：%zu 个 NAL，%zu 帧，关键帧 %d 个，%s", filePath, getVideoCodecName(codec), nals.size(),
         accessUnits.size(), keyFrameCount, shouldLoop ? "循环播放" : "播完结束");
    printStreamSummary(nals);
    return !accessUnits.empty();
}

void FileAccessUnitSource::printStreamSummary(const std::vector<NalView> &nals) const {
    std::string firstNalTypes;
    for (size_t nalIndex = 0; nalIndex < nals.size() && nalIndex < 8; ++nalIndex) {
        firstNalTypes += std::to_string(getNalType(codec, nals[nalIndex].data)) + " ";
    }
    LOGI(kTag, "开头 8 个 NAL 的类型：%s", firstNalTypes.c_str());

    // slice 头的第一个比特：H.264 是 first_mb_in_slice 的 ue(v) 编码，比特 1 表示值 0（这一帧的第一个 slice）；
    // H.265 是 first_slice_segment_in_pic_flag。为 0 说明这一帧有多个 slice，分帧规则就不成立了
    int notFirstSliceCount = 0;
    for (const NalView &nal: nals) {
        const int nalType = getNalType(codec, nal.data);
        const size_t headerBytes = codec == VideoCodec::H264 ? 1 : 2;
        if (isVclNal(codec, nalType) && nal.sizeBytes > headerBytes && (nal.data[headerBytes] & 0x80) == 0) {
            ++notFirstSliceCount;
        }
    }
    if (notFirstSliceCount > 0) {
        LOGW(kTag, "有 %d 个 slice 不是所在帧的第一个 slice：一帧多个 slice，分帧会出错", notFirstSliceCount);
    } else {
        LOGI(kTag, "每帧只有 1 个 slice（分帧规则成立）");
    }
}

void FileAccessUnitSource::rewindToBeginning() { nextFrameIndex = 0; }

VideoCodec FileAccessUnitSource::getCodec() const { return codec; }

const ParameterSets &FileAccessUnitSource::getParameterSets() const { return parameterSets; }

bool FileAccessUnitSource::isLiveSource() const { return false; }

/**
 *要点：nextFrameIndex 到末尾时，shouldLoop 为 false 返回 EndOfStream，为 true 回到第 0 帧；
 * 把 accessUnits[nextFrameIndex] 拷给 outputUnit，nextFrameIndex +1，返回 Ok
 * @param outputUnit
 * @return
 */
SourceReadResult FileAccessUnitSource::readNextAccessUnit(AccessUnit &outputUnit) {
   if (nextFrameIndex>=accessUnits.size()) {
       if (!shouldLoop) {
           return SourceReadResult::EndOfStream;
       }
       nextFrameIndex =0;
   }
    outputUnit = accessUnits[nextFrameIndex];
    ++nextFrameIndex;
    return SourceReadResult::Ok;
}
