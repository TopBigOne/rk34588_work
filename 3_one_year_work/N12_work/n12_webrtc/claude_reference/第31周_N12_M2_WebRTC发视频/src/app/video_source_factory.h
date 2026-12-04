// 按命令行选码流来源：camera（板子摄像头 + MPP 编码）或 file（H.264 裸流文件，按 30 fps 循环）
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "source/access_unit_source.h"

struct VideoSourceOptions {
    bool isCamera = true;
    std::string filePath;
    int bps = 4 * 1000 * 1000;
    int gop = 60;
    int h264Profile = 100;
    int rotation = 3;
};

// 认识的参数取走，剩下的放进 unusedArguments 交给调用方。格式不对返回 false
bool parseVideoSourceOptions(const std::vector<std::string> &arguments, VideoSourceOptions &options,
                             std::vector<std::string> &unusedArguments);
std::unique_ptr<AccessUnitSource> createVideoSource(const VideoSourceOptions &options);
