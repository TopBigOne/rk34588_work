#include "app/m3_write_ps_file.h"

#include <vector>

#include "app/app_config.h"
#include "common/log.h"
#include "ps/ps_muxer.h"
#include "sink/ps_file_writer.h"
#include "source/annexb_frame_builder.h"
#include "source/file_access_unit_source.h"

static const char *const kTag = "M3file";

int runM3WritePsFile(const std::string &inputPath, const std::string &outputPath) {
    FileAccessUnitSource source;
    if (!source.open(inputPath, 0, false)) { // fps 0 = 不节流
        return 1;
    }
    PsFileWriter writer;
    if (!writer.open(outputPath)) {
        return 1;
    }
    PsMuxer muxer;
    AccessUnit unit;
    std::vector<uint8_t> annexBBytes;
    std::vector<uint8_t> psBytes;
    int64_t frameIndex = 0;
    int keyFrameCount = 0;
    while (source.readNextAccessUnit(unit) == SourceReadResult::Ok) {
        buildAnnexBFrame(unit, source.getParameterSets(), annexBBytes);
        psBytes.clear();
        muxer.muxVideoFrame(annexBBytes.data(), annexBBytes.size(), frameIndex * 1000000 / kSourceFps,
                            unit.isKeyFrame, psBytes);
        if (!writer.write(psBytes)) {
            return 1;
        }
        keyFrameCount += unit.isKeyFrame ? 1 : 0;
        ++frameIndex;
    }
    writer.close();
    LOGI(kTag, "%lld 帧（关键帧 %d）→ %s", static_cast<long long>(frameIndex), keyFrameCount, outputPath.c_str());
    return 0;
}
