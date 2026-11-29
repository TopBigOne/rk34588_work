#include "sink/run_summary_writer.h"

#include <cerrno>
#include <cstring>
#include <filesystem>

#include "common/file_ptr.h"
#include "common/log.h"

static const char *const kTag = "RunSummary";

bool appendRunSummary(const char *summaryPath, const RunSummary &summary) {
    const bool isNewFile = !std::filesystem::exists(summaryPath);
    FilePtr filePtr(fopen(summaryPath, "a"));
    if (!filePtr) {
        LOGE(kTag, "打开 %s 失败：%s", summaryPath, strerror(errno));
        return false;
    }
    if (isNewFile) {
        fprintf(filePtr.get(), "runName,encoder,input,codec,rcMode,targetBps,gop,fixedQp,loopCount,fps,frameCount,"
                               "keyFrameCount,totalBytes,actualBps,averageQp,wallSec,cpuSec,cpuPercent,"
                               "averageEncodeMs,maxEncodeMs,smartGop,viLen,preset\n");
    }
    const double cpuPercent = summary.wallSeconds > 0 ? summary.cpuSeconds / summary.wallSeconds * 100 : 0;
    fprintf(filePtr.get(), "%s,%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%lld,%.0f,%.2f,%.3f,%.3f,%.1f,%.3f,%.3f,%d,%d,%s\n",
            summary.runName.c_str(), summary.encoderName.c_str(), summary.inputName.c_str(), summary.codecName.c_str(),
            summary.rcModeName.c_str(), summary.targetBps, summary.gopFrameCount, summary.fixedQp, summary.loopCount,
            summary.fps, summary.frameCount, summary.keyFrameCount, static_cast<long long>(summary.totalBytes),
            summary.actualBps, summary.averageQp, summary.wallSeconds, summary.cpuSeconds, cpuPercent,
            summary.averageEncodeMs, summary.maxEncodeMs, summary.isSmartGopEnabled ? 1 : 0,
            summary.virtualIntraIntervalFrameCount, summary.presetName.c_str());
    return true;
}
