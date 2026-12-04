#include "app/m1_write_flv_file.h"

#include "app/app_config.h"
#include "common/log.h"
#include "sink/flv_file_writer.h"
#include "source/file_access_unit_source.h"

static const char *const kTag = "M1";

int runM1WriteFlvFile(const std::string &inputFilePath, const std::string &outputFilePath, int frameCount) {
    FileAccessUnitSource source;
    if (!source.open(inputFilePath, 0, true)) { // 不节流；循环：要的帧数比文件长时从头接着读
        return 1;
    }
    FlvFileWriter writer;
    if (!writer.open(outputFilePath.c_str()) || !writer.writeSequenceHeader(source.getParameterSets())) {
        return 1;
    }
    TimedAccessUnit timedUnit;
    int keyFrameCount = 0;
    for (int frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
        if (source.readNextAccessUnit(timedUnit.accessUnit) != SourceReadResult::Ok) {
            LOGE(kTag, "第 %d 帧读失败", frameIndex);
            return 1;
        }
        timedUnit.ptsUs = static_cast<int64_t>(frameIndex) * 1000000 / kSourceFps;
        keyFrameCount += timedUnit.accessUnit.isKeyFrame ? 1 : 0;
        if (!writer.writeAccessUnit(timedUnit)) {
            return 1;
        }
    }
    writer.close();
    LOGI(kTag, "写完 %s：%d 帧（%d 个关键帧），%d 个 tag（含 sequence header 和 end of sequence）",
         outputFilePath.c_str(), frameCount, keyFrameCount, writer.getWrittenTagCount() - 1);
    return 0;
}
