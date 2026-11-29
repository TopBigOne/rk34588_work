// 往 std::vector<uint8_t> 末尾追加大端整数。FLV、TS、AVCDecoderConfigurationRecord 里的多字节整数都是大端
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

inline void appendU8(std::vector<uint8_t> &outputBytes, uint32_t value) {
    outputBytes.push_back(static_cast<uint8_t>(value));
}

inline void appendU16BigEndian(std::vector<uint8_t> &outputBytes, uint32_t value) {
    outputBytes.push_back(static_cast<uint8_t>(value >> 8));
    outputBytes.push_back(static_cast<uint8_t>(value));
}

inline void appendU24BigEndian(std::vector<uint8_t> &outputBytes, uint32_t value) {
    outputBytes.push_back(static_cast<uint8_t>(value >> 16));
    outputBytes.push_back(static_cast<uint8_t>(value >> 8));
    outputBytes.push_back(static_cast<uint8_t>(value));
}

inline void appendU32BigEndian(std::vector<uint8_t> &outputBytes, uint32_t value) {
    outputBytes.push_back(static_cast<uint8_t>(value >> 24));
    outputBytes.push_back(static_cast<uint8_t>(value >> 16));
    outputBytes.push_back(static_cast<uint8_t>(value >> 8));
    outputBytes.push_back(static_cast<uint8_t>(value));
}

inline void appendBytes(std::vector<uint8_t> &outputBytes, const uint8_t *data, size_t sizeBytes) {
    outputBytes.insert(outputBytes.end(), data, data + sizeBytes);
}

inline void appendBytes(std::vector<uint8_t> &outputBytes, const std::vector<uint8_t> &data) {
    outputBytes.insert(outputBytes.end(), data.begin(), data.end());
}

// 改写已经写进去的 4 字节（先占位、后回填长度时用）
inline void overwriteU32BigEndian(std::vector<uint8_t> &outputBytes, size_t offsetBytes, uint32_t value) {
    outputBytes[offsetBytes] = static_cast<uint8_t>(value >> 24);
    outputBytes[offsetBytes + 1] = static_cast<uint8_t>(value >> 16);
    outputBytes[offsetBytes + 2] = static_cast<uint8_t>(value >> 8);
    outputBytes[offsetBytes + 3] = static_cast<uint8_t>(value);
}
