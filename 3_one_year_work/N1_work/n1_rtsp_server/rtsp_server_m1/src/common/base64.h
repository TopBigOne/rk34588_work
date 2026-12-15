#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

/**
 * @brief 标准 base64 编码（RFC 4648，字母表 A-Z a-z 0-9 + /，末尾用 = 补齐）
 * @param[in] data      原始字节
 * @param[in] sizeBytes 字节数
 * @return 编码后的文本，长度 = 4 × ceil(sizeBytes / 3)
 * @note SDP 是纯文本，SPS/PPS 是二进制（里面有 0x00、换行等），所以要先转成 base64 再放进 sprop-parameter-sets
 */
std::string encodeBase64(const uint8_t *data, size_t sizeBytes);
