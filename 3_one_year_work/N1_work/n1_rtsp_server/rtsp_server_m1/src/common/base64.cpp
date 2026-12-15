#include "common/base64.h"

std::string encodeBase64(const uint8_t *data, size_t sizeBytes) {
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string encodedText;
    encodedText.reserve((sizeBytes + 2) / 3 * 4);
    // 每 3 个字节（24 位）切成 4 个 6 位，每个 6 位查表变成一个字符
    size_t byteIndex = 0;
    for (; byteIndex + 3 <= sizeBytes; byteIndex += 3) {
        const uint32_t group = (data[byteIndex] << 16) | (data[byteIndex + 1] << 8) | data[byteIndex + 2];
        encodedText += kAlphabet[(group >> 18) & 0x3F];
        encodedText += kAlphabet[(group >> 12) & 0x3F];
        encodedText += kAlphabet[(group >> 6) & 0x3F];
        encodedText += kAlphabet[group & 0x3F];
    }
    // 剩 1 或 2 个字节：不够的位补 0，缺几个字符补几个 '='
    const size_t remainingBytes = sizeBytes - byteIndex;
    if (remainingBytes == 1) {
        const uint32_t group = data[byteIndex] << 16;
        encodedText += kAlphabet[(group >> 18) & 0x3F];
        encodedText += kAlphabet[(group >> 12) & 0x3F];
        encodedText += "==";
    } else if (remainingBytes == 2) {
        const uint32_t group = (data[byteIndex] << 16) | (data[byteIndex + 1] << 8);
        encodedText += kAlphabet[(group >> 18) & 0x3F];
        encodedText += kAlphabet[(group >> 12) & 0x3F];
        encodedText += kAlphabet[(group >> 6) & 0x3F];
        encodedText += '=';
    }
    return encodedText;
}
