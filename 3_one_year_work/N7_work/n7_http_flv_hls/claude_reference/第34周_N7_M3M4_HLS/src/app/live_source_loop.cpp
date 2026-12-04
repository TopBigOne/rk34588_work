#include "app/live_source_loop.h"

#include "app/app_config.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"

static const char *const kTag = "LiveLoop";

int runLiveSourceLoop(AccessUnitSource &source, int fps, int maxDurationSeconds,
                      const std::function<void(const SharedTimedAccessUnit &timedUnitPtr)> &onAccessUnit,
                      const std::function<void(int64_t frameCount)> &onStatsTick) {
    const int64_t startSteadyTimeUs = getSteadyTimeUs();
    int64_t nextStatsTimeUs = startSteadyTimeUs + kStatsLogIntervalSeconds * 1000000LL;
    int64_t frameCount = 0;
    while (!isStopRequested()) {
        auto timedUnitPtr = std::make_shared<TimedAccessUnit>();
        const SourceReadResult readResult = source.readNextAccessUnit(timedUnitPtr->accessUnit);
        if (readResult == SourceReadResult::EndOfStream) {
            LOGI(kTag, "码流结束");
            return 0;
        }
        if (readResult == SourceReadResult::Error) {
            LOGE(kTag, "读帧出错");
            return 1;
        }
        timedUnitPtr->ptsUs = frameCount * 1000000 / fps;
        timedUnitPtr->boardWallClockMs = getUnixTimeMs();
        onAccessUnit(timedUnitPtr);
        ++frameCount;

        const int64_t nowUs = getSteadyTimeUs();
        if (nowUs >= nextStatsTimeUs) {
            onStatsTick(frameCount);
            nextStatsTimeUs += kStatsLogIntervalSeconds * 1000000LL;
        }
        if (maxDurationSeconds > 0 && nowUs - startSteadyTimeUs >= maxDurationSeconds * 1000000LL) {
            LOGI(kTag, "到了 %d 秒，退出", maxDurationSeconds);
            return 0;
        }
    }
    LOGI(kTag, "收到退出信号");
    return 0;
}
