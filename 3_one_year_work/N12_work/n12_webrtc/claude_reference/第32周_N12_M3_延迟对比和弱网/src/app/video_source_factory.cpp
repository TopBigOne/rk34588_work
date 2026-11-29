#include "app/video_source_factory.h"

#include <cstdlib>

#include "app/app_config.h"
#include "common/log.h"
#include "source/file_access_unit_source.h"
#ifdef RK_TARGET
#include "source/camera_access_unit_source.h"
#endif

static const char *kTag = "VideoSource";

bool parseVideoSourceOptions(const std::vector<std::string> &arguments, VideoSourceOptions &options,
                             std::vector<std::string> &unusedArguments) {
    for (size_t argIndex = 0; argIndex < arguments.size(); ++argIndex) {
        const std::string &argument = arguments[argIndex];
        const bool hasValue = argIndex + 1 < arguments.size();
        if (argument == "camera") {
            options.isCamera = true;
        } else if (argument == "file") {
            options.isCamera = false;
            const bool hasPath = hasValue && arguments[argIndex + 1].rfind("--", 0) != 0;
            options.filePath = hasPath ? arguments[++argIndex] : kDefaultTestStreamPath;
        } else if (argument == "--baseline") {
            options.h264Profile = 66;
        } else if (argument == "--bps" && hasValue) {
            options.bps = std::atoi(arguments[++argIndex].c_str());
        } else if (argument == "--gop" && hasValue) {
            options.gop = std::atoi(arguments[++argIndex].c_str());
        } else if (argument == "--rotation" && hasValue) {
            options.rotation = std::atoi(arguments[++argIndex].c_str());
        } else {
            unusedArguments.push_back(argument);
        }
    }
    if (options.bps <= 0 || options.gop <= 0 || options.rotation < 0 || options.rotation > 3) {
        LOGE(kTag, "编码参数不对：bps %d，gop %d，rotation %d", options.bps, options.gop, options.rotation);
        return false;
    }
    return true;
}

std::unique_ptr<AccessUnitSource> createVideoSource(const VideoSourceOptions &options) {
    if (!options.isCamera) {
        auto fileSourcePtr = std::make_unique<FileAccessUnitSource>();
        if (!fileSourcePtr->open(options.filePath, 30, true)) {
            return nullptr;
        }
        LOGI(kTag, "文件源：收到 PLI 也做不出 IDR，只能等文件里下一个 IDR");
        return fileSourcePtr;
    }
#ifdef RK_TARGET
    CameraSourceConfig cameraConfig;
    cameraConfig.bps = options.bps;
    cameraConfig.gop = options.gop;
    cameraConfig.h264Profile = options.h264Profile;
    cameraConfig.rotation = options.rotation;
    auto cameraSourcePtr = std::make_unique<CameraAccessUnitSource>();
    if (!cameraSourcePtr->open(cameraConfig)) {
        return nullptr;
    }
    return cameraSourcePtr;
#else
    LOGE(kTag, "这台机器上没有摄像头源（只有板子上编译了），用 file <路径>");
    return nullptr;
#endif
}
