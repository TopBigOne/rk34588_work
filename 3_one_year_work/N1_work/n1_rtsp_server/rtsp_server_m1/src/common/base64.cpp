#include "common/base64.h"

// 说明见 base64.h
std::string encodeBase64(const uint8_t *data, size_t sizeBytes) {
    // 64 个字符，下标 0～63 正好用 6 位表示
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string encodedText;
    encodedText.reserve((sizeBytes + 2) / 3 * 4);
    // 第 1 步 每 3 个字节（24 位）切成 4 个 6 位，每个 6 位查表变成一个字符
    //   例：SPS 开头 67 42 C0 = 011001 110100 001011 000000 → 25 52 11 0 → "Z0LA"（就是 SDP 里的 Z0LA...）
    size_t byteIndex = 0;
    for (; byteIndex + 3 <= sizeBytes; byteIndex += 3) {
        const uint32_t group = (data[byteIndex] << 16) | (data[byteIndex + 1] << 8) | data[byteIndex + 2];
        encodedText += kAlphabet[(group >> 18) & 0x3F];
        encodedText += kAlphabet[(group >> 12) & 0x3F];
        encodedText += kAlphabet[(group >> 6) & 0x3F];
        encodedText += kAlphabet[group & 0x3F];
    }
    // 第 2 步 剩 1 或 2 字节时缺的位补 0，凑不满 4 个字符的位置用 '=' 补齐，接收端靠 '=' 的个数知道原来剩几字节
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
