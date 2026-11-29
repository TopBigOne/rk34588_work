#pragma once

#include <cstddef>
#include <cstdint>

// CRC-32/MPEG-2：多项式 0x04C11DB7，初值 0xFFFFFFFF，不反转、结果不取反。TS 的 PAT、PMT 结尾 4 字节就是它。
// 校验方法：对"整个 section（含结尾 4 字节 CRC）"再算一次，结果是 0
uint32_t computeCrc32Mpeg2(const uint8_t *data, size_t sizeBytes);
