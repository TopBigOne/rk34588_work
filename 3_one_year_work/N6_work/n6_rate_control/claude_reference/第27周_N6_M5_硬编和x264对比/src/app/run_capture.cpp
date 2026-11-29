#include "app/run_capture.h"

#include "source/camera_raw_capture.h"

int runCapture(const ExperimentConfig &config) {
    return captureRawNv12ToFile(config.devicePath.c_str(), config.width, config.height, config.outputPath.c_str(),
                                config.captureFrameCount, config.warmupFrameCount)
               ? 0
               : 1;
}
