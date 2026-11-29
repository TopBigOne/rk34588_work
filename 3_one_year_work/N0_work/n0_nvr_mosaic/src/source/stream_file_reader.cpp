//
// Created by DEV on 2026/11/26.
//

#include "common/log.h"
#include <cerrno>
#include <cstring>

static const char* const kTag = "StreamReader";

#include "stream_file_reader.h"
bool StreamFileReader::open(const char* filePath, size_t requestedChunkSizeBytes) {
    filePtr.reset(fopen(filePath, "rb"));
    if (!filePtr) {
        LOGE(kTag, "打开 %s 失败：%s", filePath, strerror(errno));
        return false;
    }
    chunkSizeBytes = requestedChunkSizeBytes;
    return true;
}

bool StreamFileReader::readChunk(std::vector<uint8_t>& chunk, bool& isLastChunk) {
    chunk.resize(chunkSizeBytes);
    size_t readSizeBytes = fread(chunk.data(), 1, chunkSizeBytes, filePtr.get());
    if (readSizeBytes < chunkSizeBytes && ferror(filePtr.get())) {
        LOGE(kTag, "readChunk in error ：%s", strerror(errno));
        return false;
    }
    chunk.resize(readSizeBytes);
    isLastChunk = readSizeBytes < chunkSizeBytes;
    readBytes += static_cast<int64_t>(readSizeBytes);
    return true;
}
