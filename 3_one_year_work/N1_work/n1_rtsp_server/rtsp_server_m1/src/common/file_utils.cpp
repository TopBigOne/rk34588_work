#include "common/file_utils.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "common/log.h"

static const char *const kTag = "FileUtils";

// 两个函数的说明见 file_utils.h
bool readFileIntoMemory(const char *filePath, size_t maxSizeBytes, std::vector<uint8_t> &outputBytes) {
    outputBytes.clear();
    // "rb"：只读、二进制。Linux 上 b 没有作用，写上表示“按字节读，不做换行转换”
    FILE *file = fopen(filePath, "rb");
    if (file == nullptr) {
        LOGE(kTag, "打不开 %s：%s", filePath, strerror(errno));
        return false;
    }
    // 先跳到末尾拿文件大小，再回到开头。fseek(文件, 偏移, 基准)：SEEK_END = 从末尾算；ftell 返回当前位置（字节）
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
    // resize 先把 vector 撑到目标大小，fread 直接写进它的内存。fread(缓冲区, 每个元素字节数, 元素个数, 文件)
    // 返回实际读到的元素个数，这里元素是 1 字节，所以就是字节数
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
    // strrchr：找字符串里最后一个 '/'，找不到返回 nullptr。"/userdata/av/aaa.264" → "aaa.264"
    const char *lastSlash = strrchr(filePath, '/');
    return lastSlash == nullptr ? std::string(filePath) : std::string(lastSlash + 1);
}
