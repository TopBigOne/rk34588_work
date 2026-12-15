#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// 指向内存里的一个 NAL（不带起始码），不拥有内存：原来那块内存释放后就不能再用
struct NalView {
    const uint8_t *data = nullptr;
    size_t sizeBytes = 0;
};

/**
 * @brief 按起始码（00 00 01 或 00 00 00 01）把 Annex B 码流切成一个个 NAL
 * @param[in]  streamData      码流开头
 * @param[in]  streamSizeBytes 码流字节数
 * @param[out] outputNals      切出来的 NAL，追加在后面（不先清空）
 * @return 无
 * @note 4 字节起始码 = 前一个 NAL 末尾多一个 00 + 3 字节起始码，所以每个 NAL 末尾的 00 都去掉
 *       （标准里 NAL 的最后一个字节不会是 00，末尾的 00 只能是 trailing_zero_8bits 或起始码的一部分）。
 *       码流被截断时（只读了文件开头），最后一个 NAL 可能不完整
 */
void splitAnnexBNals(const uint8_t *streamData, size_t streamSizeBytes, std::vector<NalView> &outputNals);
