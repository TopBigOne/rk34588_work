#include "sink/frame_stats_writer.h"

#include <cerrno>
#include <cstring>

#include "common/log.h"

static const char *const kTag = "FrameStats";

bool FrameStatsWriter::open(const char *requestedPath) {
    filePtr.reset(fopen(requestedPath, "w"));
    if (!filePtr) {
        LOGE(kTag, "打开 %s 失败：%s", requestedPath, strerror(errno));
        return false;
    }
    return fprintf(filePtr.get(), "frameIndex,sizeBytes,isKeyFrame,averageQp,encodeDurationUs,isUsingLongTermRef\n") > 0;
}

bool FrameStatsWriter::writeFrameStat(const FrameStat &frameStat) {
    const int writtenChars = fprintf(filePtr.get(), "%d,%zu,%d,%d,%lld,%d\n", frameStat.frameIndex, frameStat.sizeBytes,
                                     frameStat.isKeyFrame ? 1 : 0, frameStat.averageQp,
                                     static_cast<long long>(frameStat.encodeDurationUs),
                                     frameStat.isUsingLongTermRef ? 1 : 0);
    if (writtenChars < 0) {
        LOGE(kTag, "写 CSV 失败：%s", strerror(errno));
        return false;
    }
    return true;
}
