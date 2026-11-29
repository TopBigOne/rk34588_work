#include "source/yuv_file_reader.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "common/log.h"

static const char *const kTag = "YuvReader";

bool YuvFileReader::open(const char *requestedPath, int requestedWidth, int requestedHeight, int requestedLoopCount) {
    width = requestedWidth;
    height = requestedHeight;
    loopCount = requestedLoopCount;
    finishedLoopCount = 0;
    readFrameCount = 0;
    frameSizeBytes = static_cast<size_t>(width) * height * 3 / 2;

    std::error_code fileSizeError;
    const uintmax_t fileSizeBytes = std::filesystem::file_size(requestedPath, fileSizeError);
    if (fileSizeError) {
        LOGE(kTag, "取不到 %s 的大小：%s", requestedPath, fileSizeError.message().c_str());
        return false;
    }
    if (fileSizeBytes == 0 || fileSizeBytes % frameSizeBytes != 0) {
        // 不是整数帧：多半是宽高写错了，或者录的时候没去掉每行末尾的填充
        LOGE(kTag, "%s 有 %ju 字节，不是 %zu（%dx%d NV12 一帧）的整数倍", requestedPath, fileSizeBytes, frameSizeBytes,
             width, height);
        return false;
    }
    frameCountPerLoop = static_cast<int>(fileSizeBytes / frameSizeBytes);

    filePtr.reset(fopen(requestedPath, "rb"));
    if (!filePtr) {
        LOGE(kTag, "打开 %s 失败：%s", requestedPath, strerror(errno));
        return false;
    }
    packedFrameScratch.resize(frameSizeBytes);
    LOGI(kTag, "%s：%dx%d，每遍 %d 帧，读 %d 遍", requestedPath, width, height, frameCountPerLoop, loopCount);
    return true;
}

bool YuvFileReader::readPackedFrameFromFile(uint8_t *packedDestination, bool &isEndOfInput) {
    isEndOfInput = false;
    size_t readBytes = fread(packedDestination, 1, frameSizeBytes, filePtr.get());
    if (readBytes == 0 && feof(filePtr.get())) {
        finishedLoopCount++;
        if (finishedLoopCount >= loopCount) {
            isEndOfInput = true;
            return true;
        }
        rewind(filePtr.get()); // 回到文件开头，同时清掉 EOF 标志
        readBytes = fread(packedDestination, 1, frameSizeBytes, filePtr.get());
    }
    if (readBytes != frameSizeBytes) {
        LOGE(kTag, "第 %d 帧只读到 %zu 字节（要 %zu）：%s", readFrameCount, readBytes, frameSizeBytes,
             ferror(filePtr.get()) ? strerror(errno) : "文件提前结束");
        return false;
    }
    readFrameCount++;
    return true;
}

bool YuvFileReader::readNextFrame(uint8_t *destination, int destinationHorStride, int destinationVerStride,
                                  bool &isEndOfInput) {
    if (destinationHorStride < width || destinationVerStride < height) {
        LOGE(kTag, "stride %dx%d 比画面 %dx%d 还小", destinationHorStride, destinationVerStride, width, height);
        return false;
    }
    if (!readPackedFrameFromFile(packedFrameScratch.data(), isEndOfInput)) {
        return false;
    }
    if (isEndOfInput) {
        return true;
    }

    // Y 平面：height 行，每行 width 字节，目标每行占 horStride 字节
    const uint8_t *sourceRow = packedFrameScratch.data();
    for (int row = 0; row < height; ++row) {
        memcpy(destination + static_cast<size_t>(row) * destinationHorStride, sourceRow, width);
        sourceRow += width;
    }
    // UV 平面：紧跟在 horStride × verStride 后面（不是 horStride × height），height/2 行，每行 width 字节（U、V 交错）
    uint8_t *uvDestination = destination + static_cast<size_t>(destinationHorStride) * destinationVerStride;
    for (int row = 0; row < height / 2; ++row) {
        memcpy(uvDestination + static_cast<size_t>(row) * destinationHorStride, sourceRow, width);
        sourceRow += width;
    }
    return true;
}

bool YuvFileReader::readNextPackedFrame(std::vector<uint8_t> &packedFrame, bool &isEndOfInput) {
    packedFrame.resize(frameSizeBytes);
    return readPackedFrameFromFile(packedFrame.data(), isEndOfInput);
}
