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

// 说明见 annexb_nal_splitter.h
void splitAnnexBNals(const uint8_t *streamData, size_t streamSizeBytes, std::vector<NalView> &outputNals) {
    size_t startCodeIndex = findStartCode(streamData, streamSizeBytes, 0);
    while (startCodeIndex < streamSizeBytes) {
        // 第 1 步 NAL 从起始码 00 00 01 后面开始，到下一个起始码之前结束（没有下一个就到码流末尾）
        const size_t nalStartIndex = startCodeIndex + 3;
        const size_t nextStartCodeIndex = findStartCode(streamData, streamSizeBytes, nalStartIndex);
        size_t nalEndIndex = nextStartCodeIndex; // 不含
        // 第 2 步 去掉末尾的 00：4 字节起始码多出来的那个 00，以及 trailing_zero_8bits。
        //   NAL 内部不会出现 00 00 01：编码器遇到 00 00 后面跟 00～03 时会插一个防竞争字节 03（emulation prevention），
        //   所以按 00 00 01 切不会切到 NAL 中间
        while (nalEndIndex > nalStartIndex && streamData[nalEndIndex - 1] == 0) {
            --nalEndIndex;
        }
        // 第 3 步 长度为 0（两个起始码挨着）就跳过
        if (nalEndIndex > nalStartIndex) {
            outputNals.push_back(NalView{streamData + nalStartIndex, nalEndIndex - nalStartIndex});
        }
        startCodeIndex = nextStartCodeIndex;
    }
}
