//
// Created by DEV on 2026/11/26.
//

#include "source/stream_file_reader.h"

#include "common/log.h"
#include <cerrno> // errno
#include <cstring> // strerror

static const char* const kTag = "StreamReader";

/**
 * @brief 打开码流文件
 * @param[in] filePath                 文件路径
 * @param[in] requestedChunkSizeBytes  每次读多少字节
 * @return true = 成功；false = 失败（已打印原因）
 * @note "rb"：只读、二进制。Linux 上 b 没有作用，写上是为了说明这是二进制文件
 */
bool StreamFileReader::open(const char* filePath, size_t requestedChunkSizeBytes) {
    // fopen 失败返回 nullptr，原因写在全局变量 errno 里，strerror 把它翻成文字（例如 No such file or directory）
    filePtr.reset(fopen(filePath, "rb"));
    if (!filePtr) {
        LOGE(kTag, "打开 %s 失败：%s", filePath, strerror(errno));
        return false;
    }
    chunkSizeBytes = requestedChunkSizeBytes;
    return true;
}

/**
 * @brief 读下一块
 * @param[out] chunk        读到的数据
 * @param[out] isLastChunk  true = 这是最后一块
 * @return true = 成功；false = 读出错（已打印原因）
 * @note fread 返回的字节数比要的少，有两种可能：读到文件末尾（正常），或者出错。用 ferror 区分
 */
bool StreamFileReader::readChunk(std::vector<uint8_t>& chunk, bool& isLastChunk) {
    // 第 1 步 先把 chunk 撑到一整块那么大，fread 直接写进它的内存（chunk.data()）
    chunk.resize(chunkSizeBytes);
    // fread(目标地址, 每个元素几字节, 最多读几个元素, 文件)：元素大小写 1，返回值就是读到的字节数
    const size_t chunkReadBytes = fread(chunk.data(), 1, chunkSizeBytes, filePtr.get());
    if (chunkReadBytes < chunkSizeBytes && ferror(filePtr.get())) {
        LOGE(kTag, "fread 出错：%s", strerror(errno));
        return false;
    }

    // 第 2 步 缩回实际读到的大小；读不满一整块说明到了文件末尾
    chunk.resize(chunkReadBytes);
    isLastChunk = chunkReadBytes < chunkSizeBytes;
    readBytes += static_cast<int64_t>(chunkReadBytes);
    return true;
}
