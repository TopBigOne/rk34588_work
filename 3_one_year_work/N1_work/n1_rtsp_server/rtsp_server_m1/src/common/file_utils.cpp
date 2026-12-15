#include "common/file_utils.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "common/log.h"

static const char *const kTag = "FileUtils";

bool readFileIntoMemory(const char *filePath, size_t maxSizeBytes, std::vector<uint8_t> &outputBytes) {
    outputBytes.clear();
    FILE *file = fopen(filePath, "rb");
    if (file == nullptr) {
        LOGE(kTag, "打不开 %s：%s", filePath, strerror(errno));
        return false;
    }
    // 先跳到末尾拿文件大小，再回到开头
    fseek(file, 0, SEEK_END);
    const long fileSizeBytes = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (fileSizeBytes <= 0) {
        LOGE(kTag, "%s 是空文件或拿不到大小", filePath);
        fclose(file);
        return false;
    }
    size_t readSizeBytes = static_cast<size_t>(fileSizeBytes);
    if (maxSizeBytes != 0 && readSizeBytes > maxSizeBytes) {
        readSizeBytes = maxSizeBytes;
    }
    outputBytes.resize(readSizeBytes);
    const size_t actualReadBytes = fread(outputBytes.data(), 1, readSizeBytes, file);
    fclose(file);
    if (actualReadBytes != readSizeBytes) {
        LOGE(kTag, "%s 只读到 %zu / %zu 字节", filePath, actualReadBytes, readSizeBytes);
        outputBytes.clear();
        return false;
    }
    LOGI(kTag, "读入 %s 的 %zu 字节（文件共 %ld 字节）", filePath, readSizeBytes, fileSizeBytes);
    return true;
}

std::string getFileName(const char *filePath) {
    const char *lastSlash = strrchr(filePath, '/');
    return lastSlash == nullptr ? std::string(filePath) : std::string(lastSlash + 1);
}
