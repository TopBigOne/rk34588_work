#include "media/annexb_nal_splitter.h"

/**
 * @brief 从 searchStartIndex 开始找下一个 3 字节起始码 00 00 01
 * @param[in] streamData       码流
 * @param[in] streamSizeBytes  码流字节数
 * @param[in] searchStartIndex 从第几个字节开始找
 * @return 起始码第一个 00 的位置；找不到返回 streamSizeBytes
 */
static size_t findStartCode(const uint8_t *streamData, size_t streamSizeBytes, size_t searchStartIndex) {
    for (size_t byteIndex = searchStartIndex; byteIndex + 3 <= streamSizeBytes; ++byteIndex) {
        if (streamData[byteIndex] == 0 && streamData[byteIndex + 1] == 0 && streamData[byteIndex + 2] == 1) {
            return byteIndex;
        }
    }
    return streamSizeBytes;
}

void splitAnnexBNals(const uint8_t *streamData, size_t streamSizeBytes, std::vector<NalView> &outputNals) {
    size_t startCodeIndex = findStartCode(streamData, streamSizeBytes, 0);
    while (startCodeIndex < streamSizeBytes) {
        const size_t nalStartIndex = startCodeIndex + 3;
        const size_t nextStartCodeIndex = findStartCode(streamData, streamSizeBytes, nalStartIndex);
        size_t nalEndIndex = nextStartCodeIndex; // 不含
        // 去掉末尾的 00：4 字节起始码多出来的那个 00，以及 trailing_zero_8bits
        while (nalEndIndex > nalStartIndex && streamData[nalEndIndex - 1] == 0) {
            --nalEndIndex;
        }
        if (nalEndIndex > nalStartIndex) {
            outputNals.push_back(NalView{streamData + nalStartIndex, nalEndIndex - nalStartIndex});
        }
        startCodeIndex = nextStartCodeIndex;
    }
}
