#include "mux/flv_tag_builder.h"

#include <cstring>

#include "common/byte_writer.h"

namespace {

constexpr uint8_t kAvcCodecId = 7;
constexpr uint8_t kAvcPacketTypeSequenceHeader = 0;
constexpr uint8_t kAvcPacketTypeNalu = 1;
constexpr uint8_t kAvcPacketTypeEndOfSequence = 2;

// AMF0 类型标记
constexpr uint8_t kAmf0Number = 0x00;
constexpr uint8_t kAmf0String = 0x02;
constexpr uint8_t kAmf0EcmaArray = 0x08;
constexpr uint8_t kAmf0ObjectEnd = 0x09;

void appendAmf0StringBody(std::vector<uint8_t> &outputBytes, const char *text) {
    const size_t textLength = std::strlen(text);
    appendU16BigEndian(outputBytes, static_cast<uint32_t>(textLength));
    appendBytes(outputBytes, reinterpret_cast<const uint8_t *>(text), textLength);
}

void appendAmf0Number(std::vector<uint8_t> &outputBytes, double value) {
    appendU8(outputBytes, kAmf0Number);
    uint64_t valueBits = 0;
    std::memcpy(&valueBits, &value, sizeof(valueBits)); // IEEE 754 double，大端写出
    appendU32BigEndian(outputBytes, static_cast<uint32_t>(valueBits >> 32));
    appendU32BigEndian(outputBytes, static_cast<uint32_t>(valueBits));
}

std::vector<uint8_t> buildAvcTagDataHeader(bool isKeyFrame, uint8_t avcPacketType, int32_t compositionTimeMs) {
    std::vector<uint8_t> tagData;
    const uint8_t frameType = isKeyFrame ? 1 : 2;
    appendU8(tagData, static_cast<uint32_t>(frameType << 4 | kAvcCodecId));
    appendU8(tagData, avcPacketType);
    appendU24BigEndian(tagData, static_cast<uint32_t>(compositionTimeMs) & 0xFFFFFF); // 有符号 24 位
    return tagData;
}

} // namespace

std::vector<uint8_t> buildFlvFileHeader(bool hasVideo, bool hasAudio) {
    std::vector<uint8_t> headerBytes = {'F', 'L', 'V', 1};
    appendU8(headerBytes, (hasAudio ? 0x04 : 0) | (hasVideo ? 0x01 : 0));
    appendU32BigEndian(headerBytes, 9); // 头长度
    appendU32BigEndian(headerBytes, 0); // PreviousTagSize0
    return headerBytes;
}

std::vector<uint8_t> buildFlvTag(uint8_t tagType, uint32_t timestampMs, const std::vector<uint8_t> &tagData) {
    std::vector<uint8_t> tagBytes;
    tagBytes.reserve(kFlvTagHeaderBytes + tagData.size() + 4);
    appendU8(tagBytes, tagType);
    appendU24BigEndian(tagBytes, static_cast<uint32_t>(tagData.size()));
    appendU24BigEndian(tagBytes, timestampMs & 0xFFFFFF); // 时间戳低 24 位
    appendU8(tagBytes, timestampMs >> 24);                // 时间戳扩展：高 8 位（4.6 小时以后才用得到）
    appendU24BigEndian(tagBytes, 0);                      // StreamID，总是 0
    appendBytes(tagBytes, tagData);
    appendU32BigEndian(tagBytes, static_cast<uint32_t>(kFlvTagHeaderBytes + tagData.size()));
    return tagBytes;
}

std::vector<uint8_t> buildAvcSequenceHeaderTagData(const std::vector<uint8_t> &avcDecoderConfigurationRecord) {
    std::vector<uint8_t> tagData = buildAvcTagDataHeader(true, kAvcPacketTypeSequenceHeader, 0);
    appendBytes(tagData, avcDecoderConfigurationRecord);
    return tagData;
}

std::vector<uint8_t> buildAvcFrameTagData(bool isKeyFrame, const std::vector<uint8_t> &avccFrameBytes,
                                          int32_t compositionTimeMs) {
    std::vector<uint8_t> tagData = buildAvcTagDataHeader(isKeyFrame, kAvcPacketTypeNalu, compositionTimeMs);
    appendBytes(tagData, avccFrameBytes);
    return tagData;
}

std::vector<uint8_t> buildAvcEndOfSequenceTagData() {
    return buildAvcTagDataHeader(true, kAvcPacketTypeEndOfSequence, 0);
}

std::vector<uint8_t> buildBoardClockScriptTagData(int64_t boardTimeMs, int64_t streamTimeMs) {
    std::vector<uint8_t> tagData;
    appendU8(tagData, kAmf0String);
    appendAmf0StringBody(tagData, "onBoardClock");
    appendU8(tagData, kAmf0EcmaArray);
    appendU32BigEndian(tagData, 2); // 元素个数（只是提示，解析器靠结尾的 00 00 09 判断结束）
    appendAmf0StringBody(tagData, "boardTimeMs");
    appendAmf0Number(tagData, static_cast<double>(boardTimeMs)); // double 能精确表示到 2^53，毫秒时间戳够用
    appendAmf0StringBody(tagData, "streamTimeMs");
    appendAmf0Number(tagData, static_cast<double>(streamTimeMs));
    appendU16BigEndian(tagData, 0); // 空名字 + 0x09 = 对象结束
    appendU8(tagData, kAmf0ObjectEnd);
    return tagData;
}
