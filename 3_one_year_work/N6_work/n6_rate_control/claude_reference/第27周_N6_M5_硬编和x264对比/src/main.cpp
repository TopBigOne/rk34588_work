#include <string>

#include "app/experiment_args.h"
#include "app/run_capture.h"
#include "app/run_mpp_encode.h"
#include "app/run_x264_encode.h"
#include "common/log.h"

static const char *const kTag = "Main";

int main(int argc, char **argv) {
    ExperimentConfig config;
    std::string errorMessage;
    if (!parseExperimentArgs(argc, argv, config, errorMessage)) {
        LOGE(kTag, "%s", errorMessage.c_str());
        printExperimentUsage();
        return 1;
    }
    switch (config.command) {
    case ExperimentCommand::Capture:
        return runCapture(config);
    case ExperimentCommand::MppEncode:
        return runMppEncode(config);
    case ExperimentCommand::X264Encode:
        return runX264Encode(config);
    case ExperimentCommand::ReadOnlyBaseline:
        return runReadOnlyBaseline(config);
    case ExperimentCommand::Help:
        break;
    }
    printExperimentUsage();
    return 0;
}
