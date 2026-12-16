#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Annex B 格式（H.264 标准附录 B，.264 / .h265 裸码流文件都是这种格式）：
// 每个 NAL 前面放一个起始码 00 00 01（或 00 00 00 01），读的人靠找起始码把 NAL 一个个切出来：
//
//   00 00 00 01 | 67 42 C0 28 ...（SPS）| 00 00 00 01 | 68 C9 23 2C（PPS）| 00 00 01 | 65 88 84 ...（IDR）
//
// RTP 打包时发的是去掉起始码的 NAL：RTP 自己有包边界，不需要起始码；接收端解码前再加回去

/**
 * 一个 NAL 在码流内存里的位置（不拷贝数据，只记指针和长度），不拥有内存：原来那块内存释放后就不能再用
 * data 指向 NAL 头（起始码后面的第一个字节），不含起始码
 */
struct NalView {
    const uint8_t *data = nullptr; // 指向原码流内存，码流释放后就不能用了
    size_t sizeBytes = 0;          // NAL 字节数（不含起始码）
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
