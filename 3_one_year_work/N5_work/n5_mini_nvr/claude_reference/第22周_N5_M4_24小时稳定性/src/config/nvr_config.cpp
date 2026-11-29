#include "config/nvr_config.h"

#include <sys/stat.h>

#include <fstream>
#include <map>
#include <utility>

#include "common/log.h"

static const char *const kTag = "NvrConfig";

// 数字自己解析，不用 strtoll / sscanf / std::stoi：工具链的头文件是 glibc 2.38，会链接到 __isoc23_strtol 这类
// 新符号，板子上的 glibc 可能没有（N4 第 40 周踩过的坑，memory/project_qt_player_plan.md）
static bool parseNonNegativeInt64(const std::string &text, int64_t &outputValue) {
    if (text.empty() || text.size() > 18) {
        return false;
    }
    int64_t value = 0;
    for (char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
        value = value * 10 + (character - '0');
    }
    outputValue = value;
    return true;
}

// 只认 “整数” 或 “整数.小数”，例如 0.25、1、0.5
static bool parseNonNegativeFloat(const std::string &text, float &outputValue) {
    const size_t dotPosition = text.find('.');
    const std::string integerPart = text.substr(0, dotPosition);
    const std::string fractionPart = dotPosition == std::string::npos ? "" : text.substr(dotPosition + 1);
    int64_t integerValue = 0;
    if (!parseNonNegativeInt64(integerPart, integerValue)) {
        return false;
    }
    double value = static_cast<double>(integerValue);
    double placeValue = 0.1;
    for (char character : fractionPart) {
        if (character < '0' || character > '9') {
            return false;
        }
        value += (character - '0') * placeValue;
        placeValue /= 10;
    }
    if (dotPosition != std::string::npos && fractionPart.empty()) {
        return false; // “1.” 不认
    }
    outputValue = static_cast<float>(value);
    return true;
}

static std::string trimSpaces(const std::string &text) {
    const size_t firstIndex = text.find_first_not_of(" \t\r");
    if (firstIndex == std::string::npos) {
        return "";
    }
    const size_t lastIndex = text.find_last_not_of(" \t\r");
    return text.substr(firstIndex, lastIndex - firstIndex + 1);
}

static bool isDirectory(const std::string &path) {
    struct stat pathStat = {};
    return stat(path.c_str(), &pathStat) == 0 && S_ISDIR(pathStat.st_mode);
}

namespace {

// 一行配置：值 + 在第几行（报错用）
struct ConfigValue {
    std::string text;
    int lineNumber = 0;
};

class ConfigReader {
public:
    ConfigReader(std::map<std::string, ConfigValue> &requestedValues, std::string requestedFilePath)
        : values(requestedValues), filePath(std::move(requestedFilePath)) {}

    // 取一个整数字段：不存在就用默认值；存在但不是数字、或不在 [minValue, maxValue] 里就报错
    bool readInt(const std::string &key, int64_t minValue, int64_t maxValue, int64_t &inOutValue) {
        auto iterator = values.find(key);
        if (iterator == values.end()) {
            return true;
        }
        int64_t value = 0;
        if (!parseNonNegativeInt64(iterator->second.text, value) || value < minValue || value > maxValue) {
            LOGE(kTag, "%s 第 %d 行：%s = \"%s\" 不对，要 %lld～%lld 的整数", filePath.c_str(),
                 iterator->second.lineNumber, key.c_str(), iterator->second.text.c_str(),
                 static_cast<long long>(minValue), static_cast<long long>(maxValue));
            return false;
        }
        inOutValue = value;
        values.erase(iterator);
        return true;
    }

    bool readInt(const std::string &key, int minValue, int maxValue, int &inOutValue) {
        int64_t value = inOutValue;
        if (!readInt(key, static_cast<int64_t>(minValue), static_cast<int64_t>(maxValue), value)) {
            return false;
        }
        inOutValue = static_cast<int>(value);
        return true;
    }

    bool readFloat(const std::string &key, float minValue, float maxValue, float &inOutValue) {
        auto iterator = values.find(key);
        if (iterator == values.end()) {
            return true;
        }
        float value = 0;
        if (!parseNonNegativeFloat(iterator->second.text, value) || value < minValue || value > maxValue) {
            LOGE(kTag, "%s 第 %d 行：%s = \"%s\" 不对，要 %.2f～%.2f 的小数", filePath.c_str(),
                 iterator->second.lineNumber, key.c_str(), iterator->second.text.c_str(), minValue, maxValue);
            return false;
        }
        inOutValue = value;
        values.erase(iterator);
        return true;
    }

    // 字符串字段：不存在就保持原值；isRequired = true 时不存在或为空就报错
    bool readString(const std::string &key, bool isRequired, std::string &inOutValue) {
        auto iterator = values.find(key);
        if (iterator == values.end() || iterator->second.text.empty()) {
            if (isRequired) {
                const int lineNumber = iterator == values.end() ? 0 : iterator->second.lineNumber;
                if (lineNumber > 0) {
                    LOGE(kTag, "%s 第 %d 行：%s 不能为空", filePath.c_str(), lineNumber, key.c_str());
                } else {
                    LOGE(kTag, "%s：缺少 %s", filePath.c_str(), key.c_str());
                }
                return false;
            }
            if (iterator != values.end()) {
                values.erase(iterator);
            }
            return true;
        }
        inOutValue = iterator->second.text;
        values.erase(iterator);
        return true;
    }

    bool readBool(const std::string &key, bool &inOutValue) {
        auto iterator = values.find(key);
        if (iterator == values.end()) {
            return true;
        }
        if (iterator->second.text != "0" && iterator->second.text != "1") {
            LOGE(kTag, "%s 第 %d 行：%s = \"%s\" 不对，要 0 或 1", filePath.c_str(), iterator->second.lineNumber,
                 key.c_str(), iterator->second.text.c_str());
            return false;
        }
        inOutValue = iterator->second.text == "1";
        values.erase(iterator);
        return true;
    }

    int getLineNumber(const std::string &key) const {
        auto iterator = values.find(key);
        return iterator == values.end() ? 0 : iterator->second.lineNumber;
    }

private:
    std::map<std::string, ConfigValue> &values; // 读走一个删一个，最后剩下的就是不认识的字段
    std::string filePath;
};

} // namespace

bool loadNvrConfig(const std::string &configFilePath, NvrConfig &outputConfig, bool checkRecordRootExists) {
    // 第 1 步 按行读成 key → 值
    std::ifstream configFile(configFilePath);
    if (!configFile) {
        LOGE(kTag, "打不开配置文件 %s", configFilePath.c_str());
        return false;
    }
    std::map<std::string, ConfigValue> values;
    std::string lineText;
    int lineNumber = 0;
    while (std::getline(configFile, lineText)) {
        lineNumber++;
        const std::string trimmedLine = trimSpaces(lineText);
        if (trimmedLine.empty() || trimmedLine[0] == '#') {
            continue;
        }
        const size_t equalPosition = trimmedLine.find('=');
        if (equalPosition == std::string::npos) {
            LOGE(kTag, "%s 第 %d 行：没有 '='：%s", configFilePath.c_str(), lineNumber, trimmedLine.c_str());
            return false;
        }
        const std::string key = trimSpaces(trimmedLine.substr(0, equalPosition));
        const std::string valueText = trimSpaces(trimmedLine.substr(equalPosition + 1));
        if (key.empty()) {
            LOGE(kTag, "%s 第 %d 行：'=' 前面没有字段名", configFilePath.c_str(), lineNumber);
            return false;
        }
        if (values.count(key) > 0) {
            LOGE(kTag, "%s 第 %d 行：%s 重复了（第 %d 行已经写过）", configFilePath.c_str(), lineNumber, key.c_str(),
                 values[key].lineNumber);
            return false;
        }
        values[key] = {valueText, lineNumber};
    }

    // 第 2 步 逐个字段取出来
    NvrConfig config;
    ConfigReader reader(values, configFilePath);
    int detectChannelCount = 0;
    int detectFirstLineNumber = 0;
    for (int channelIndex = 0; channelIndex < kMaxChannelCount; channelIndex++) {
        const std::string prefix = "channel." + std::to_string(channelIndex) + ".";
        if (values.count(prefix + "url") == 0) {
            break; // 通道编号从 0 开始连续：缺了第 N 路，后面的就不看了（剩下的会当成“不认识的字段”报错）
        }
        ChannelConfig channelConfig;
        channelConfig.channelIndex = channelIndex;
        const int detectLineNumber = reader.getLineNumber(prefix + "detect");
        if (!reader.readString(prefix + "url", true, channelConfig.rtspUrl) ||
            !reader.readBool(prefix + "detect", channelConfig.shouldDetect)) {
            return false;
        }
        if (channelConfig.shouldDetect) {
            detectChannelCount++;
            if (detectChannelCount == 1) {
                detectFirstLineNumber = detectLineNumber;
            } else {
                LOGE(kTag, "%s 第 %d 行：%sdetect = 1，但第 %d 行已经有一路开了检测；只能有一路（NPU 只给一路用，计划 4.2 节）",
                     configFilePath.c_str(), detectLineNumber, prefix.c_str(), detectFirstLineNumber);
                return false;
            }
        }
        config.channels.push_back(channelConfig);
    }
    if (config.channels.empty()) {
        LOGE(kTag, "%s：至少要有 channel.0.url", configFilePath.c_str());
        return false;
    }

    int64_t minFreeMb = 2048;
    int64_t maxTotalMb = 0;
    if (!reader.readString("record.root", true, config.recordRootPath) ||
        !reader.readString("record.database", false, config.recordDatabasePath) ||
        !reader.readInt("record.segment_seconds", 5, 3600, config.segmentDurationSeconds) ||
        !reader.readInt("record.min_free_mb", static_cast<int64_t>(0), static_cast<int64_t>(1) << 30, minFreeMb) ||
        !reader.readInt("record.max_total_mb", static_cast<int64_t>(0), static_cast<int64_t>(1) << 30, maxTotalMb) ||
        !reader.readInt("record.queue_frames", 30, 3000, config.recordQueueCapacityFrameCount) ||
        !reader.readString("event.directory", false, config.eventDirectory) ||
        !reader.readString("event.database", false, config.eventDatabasePath) ||
        !reader.readInt("mosaic.width", 320, 3840, config.mosaicWidth) ||
        !reader.readInt("mosaic.height", 240, 2160, config.mosaicHeight) ||
        !reader.readInt("mosaic.fps", 1, 60, config.mosaicFps) ||
        !reader.readInt("decode.queue_frames", 2, 120, config.decodeQueueCapacityFrameCount) ||
        !reader.readInt("preview.queue_frames", 1, 8, config.previewQueueCapacityFrameCount) ||
        !reader.readInt("source.reconnect_interval_ms", 100, 60000, config.reconnectIntervalMs) ||
        !reader.readString("detect.model", detectChannelCount > 0, config.detectModelPath) ||
        !reader.readFloat("detect.score_threshold", 0.0f, 1.0f, config.detectScoreThreshold)) {
        return false;
    }
    config.storageQuota.minFreeBytes = minFreeMb * 1024 * 1024;
    config.storageQuota.maxTotalRecordingBytes = maxTotalMb * 1024 * 1024;

    // 第 3 步 剩下的都是不认识的字段：多半是拼错了，直接报错比悄悄忽略好
    if (!values.empty()) {
        const auto &[unknownKey, unknownValue] = *values.begin();
        LOGE(kTag, "%s 第 %d 行：不认识的字段 %s（通道编号要从 0 开始连续）", configFilePath.c_str(),
             unknownValue.lineNumber, unknownKey.c_str());
        return false;
    }

    // 第 4 步 字段之间的检查
    if (config.mosaicWidth % 4 != 0 || config.mosaicHeight % 4 != 0) {
        LOGE(kTag, "%s：mosaic.width / mosaic.height 要是 4 的倍数（2×2 每格的宽高要是偶数，RGA 的要求）",
             configFilePath.c_str());
        return false;
    }
    while (config.recordRootPath.size() > 1 && config.recordRootPath.back() == '/') {
        config.recordRootPath.pop_back();
    }
    if (checkRecordRootExists && !isDirectory(config.recordRootPath)) {
        LOGE(kTag, "%s：record.root = %s 不存在或不是目录（U 盘插了吗？先 adb shell mount 看挂载点）",
             configFilePath.c_str(), config.recordRootPath.c_str());
        return false;
    }
    if (config.recordDatabasePath.empty()) {
        config.recordDatabasePath = config.recordRootPath + "/record_index.db";
    }
    if (config.eventDirectory.empty()) {
        config.eventDirectory = config.recordRootPath + "/events";
    }
    if (config.eventDatabasePath.empty()) {
        config.eventDatabasePath = config.recordRootPath + "/event_index.db";
    }
    outputConfig = config;
    return true;
}

void printNvrConfig(const NvrConfig &config) {
    LOGI(kTag, "%zu 路：", config.channels.size());
    for (const ChannelConfig &channelConfig : config.channels) {
        LOGI(kTag, "  ch%d  %s%s", channelConfig.channelIndex, channelConfig.rtspUrl.c_str(),
             channelConfig.shouldDetect ? "  [检测]" : "");
    }
    LOGI(kTag, "录像：%s，每段 %d 秒，剩余低于 %lld MB 或总量高于 %lld MB（0 = 不限）就删最早的段",
         config.recordRootPath.c_str(), config.segmentDurationSeconds,
         static_cast<long long>(config.storageQuota.minFreeBytes / 1024 / 1024),
         static_cast<long long>(config.storageQuota.maxTotalRecordingBytes / 1024 / 1024));
    LOGI(kTag, "录像索引：%s；事件：%s，事件索引：%s", config.recordDatabasePath.c_str(),
         config.eventDirectory.c_str(), config.eventDatabasePath.c_str());
    LOGI(kTag, "拼图：%dx%d @ %d fps", config.mosaicWidth, config.mosaicHeight, config.mosaicFps);
    LOGI(kTag, "队列：录像 %d 帧、解码 %d 帧、预览 %d 帧；断线后每 %d ms 重连一次", config.recordQueueCapacityFrameCount,
         config.decodeQueueCapacityFrameCount, config.previewQueueCapacityFrameCount, config.reconnectIntervalMs);
    if (!config.detectModelPath.empty()) {
        LOGI(kTag, "检测：模型 %s，置信度阈值 %.2f", config.detectModelPath.c_str(), config.detectScoreThreshold);
    }
}
