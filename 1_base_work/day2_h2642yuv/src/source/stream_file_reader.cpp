#include "source/stream_file_reader.h"
#include "common/log.h"

#include <cstdio>
static const char *kTAG = "StreamFileReader";

bool StreamFileReader::open(const std::string &requestedFilePath) {
    // 第 1 步 打开文件。"rb" = 只读 + 二进制（不做换行符转换）；失败返回 nullptr
    inputFilePtr.reset(fopen(requestedFilePath.c_str(), "rb"));
    if (!inputFilePtr) {
        printf("[reader] 打不开输入文件 %s\n", requestedFilePath.c_str());
        return false;
    }

    // 第 2 步 量文件大小：fseek 移到文件末尾，ftell 返回当前位置（= 文件字节数），再 fseek 回开头
    FILE *inputFile = inputFilePtr.get();
    fseek(inputFile, 0L, SEEK_END);
    fileSizeBytes = static_cast<size_t>(ftell(inputFile));
    fseek(inputFile, 0L, SEEK_SET);

    // 第 3 步 准备一块固定大小的缓冲区，之后每次 fread 都写进这里
    chunkBuffer.resize(kChunkSizeBytes);
    readTotalBytes = 0;

    printf("[reader] 打开 %s，%zu 字节\n", requestedFilePath.c_str(), fileSizeBytes);
    return true;
}

StreamChunk StreamFileReader::readNextChunk() {
    LOGD(kTAG, "readNextChunk");
    // fread(目标地址, 每个元素的字节数, 元素个数, 文件)：返回实际读到的元素个数。
    // 这里元素是 1 字节，所以返回值就是读到的字节数；到文件末尾时会小于 kChunkSizeBytes
    // fread 读完后，文件的当前位置（FILE 里记的“下次从第几个字节读”）自动往后移 readBytes 个字节
    // （不一定是 kChunkSizeBytes：最后一块只移剩下的字节数），所以下次调用接着读下一块。
    // inputFilePtr 本身（FILE* 这个地址）不变。回到开头用 fseek，见 rewindToStart()
    size_t readBytes = fread(chunkBuffer.data(), 1, kChunkSizeBytes, inputFilePtr.get());
    readTotalBytes += readBytes;
    LOGI(kTAG, "    readBytes : %lu",readBytes);

    StreamChunk chunk;
    chunk.data = chunkBuffer.data();
    chunk.sizeBytes = readBytes;
    // 没读满一块，或者累计读到的字节数已经到文件大小 → 这是最后一块（判断条件和原来的 read_normal_file 一样）
    chunk.isLastChunk = (readBytes < kChunkSizeBytes) || (readTotalBytes >= fileSizeBytes);
    return chunk;
}

void StreamFileReader::rewindToStart() {
    // fseek(文件, 偏移, SEEK_SET)：把读写位置设到“从文件开头数第 0 个字节”
    fseek(inputFilePtr.get(), 0L, SEEK_SET);
    readTotalBytes = 0;
}
