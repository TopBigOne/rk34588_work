#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "storage/storage_reclaimer.h"

constexpr int kMaxChannelCount = 4; // 2×2 拼图

struct ChannelConfig {
    int channelIndex = 0;      // 0～3，也是拼图的格子编号
    std::string rtspUrl;       // rtsp://127.0.0.1:8554/live/ch0
    bool shouldDetect = false; // 只有一路能为 true
};

struct NvrConfig {
    std::vector<ChannelConfig> channels; // 按 channelIndex 排好，0 开始连续
    std::string recordRootPath;          // 录像根目录，必须已存在（U 盘挂载点下）
    std::string recordDatabasePath;      // 默认 <recordRootPath>/record_index.db
    std::string eventDirectory;          // 默认 <recordRootPath>/events
    std::string eventDatabasePath;       // 默认 <recordRootPath>/event_index.db（和录像索引分开两个文件，见 1_实现记录.md）
    int segmentDurationSeconds = 60;
    StorageQuota storageQuota;           // record.min_free_mb、record.max_total_mb
    int mosaicWidth = 1920;
    int mosaicHeight = 1080;
    int mosaicFps = 30;
    std::string detectModelPath;         // 有一路 detect = 1 时必填
    float detectScoreThreshold = 0.25f;  // 0～1
    int recordQueueCapacityFrameCount = 300; // 约 10 秒
    int decodeQueueCapacityFrameCount = 30;
    int previewQueueCapacityFrameCount = 3;
    int reconnectIntervalMs = 2000;
};

// 读 key=value 配置文件（# 开头是注释），校验。失败时已打印“第几行、哪个字段、为什么”，返回 false。
// checkRecordRootExists = false：只校验格式（Mac 单测用）
bool loadNvrConfig(const std::string &configFilePath, NvrConfig &outputConfig, bool checkRecordRootExists = true);

// 把配置按“4 路计划”打印出来（check-config 用）
void printNvrConfig(const NvrConfig &config);
