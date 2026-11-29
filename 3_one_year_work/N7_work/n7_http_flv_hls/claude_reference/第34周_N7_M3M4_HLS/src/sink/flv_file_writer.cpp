#include "sink/flv_file_writer.h"

#include "common/log.h"
#include "mux/avc_decoder_config.h"
#include "mux/flv_tag_builder.h"

static const char *const kTag = "FlvFileWriter";

bool FlvFileWriter::open(const char *filePath) {
    filePtr.reset(fopen(filePath, "wb"));
    if (!filePtr) {
        LOGE(kTag, "打不开 %s", filePath);
        return false;
    }
    writtenTagCount = 0;
    return writeBytes(buildFlvFileHeader(true, false));
}

bool FlvFileWriter::writeSequenceHeader(const ParameterSets &parameterSets) {
    const std::vector<uint8_t> configRecord = buildAvcDecoderConfigurationRecord(parameterSets);
    if (configRecord.empty()) {
        LOGE(kTag, "SPS/PPS 不完整，拼不出 AVCDecoderConfigurationRecord");
        return false;
    }
    return writeBytes(buildFlvTag(flv_tag_type::kVideo, 0, buildAvcSequenceHeaderTagData(configRecord)));
}

bool FlvFileWriter::writeAccessUnit(const TimedAccessUnit &timedUnit) {
    lastTimestampMs = static_cast<uint32_t>(timedUnit.ptsUs / 1000);
    const std::vector<uint8_t> avccBytes = convertAccessUnitToAvcc(timedUnit.accessUnit, true);
    const std::vector<uint8_t> tagData = buildAvcFrameTagData(timedUnit.accessUnit.isKeyFrame, avccBytes, 0);
    return writeBytes(buildFlvTag(flv_tag_type::kVideo, lastTimestampMs, tagData));
}

void FlvFileWriter::close() {
    if (filePtr) {
        writeBytes(buildFlvTag(flv_tag_type::kVideo, lastTimestampMs, buildAvcEndOfSequenceTagData()));
        filePtr.reset();
    }
}

bool FlvFileWriter::writeBytes(const std::vector<uint8_t> &bytes) {
    if (fwrite(bytes.data(), 1, bytes.size(), filePtr.get()) != bytes.size()) {
        LOGE(kTag, "写文件失败");
        return false;
    }
    ++writtenTagCount;
    return true;
}
