#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief 把文件读进内存
 * @param[in]  filePath     文件路径
 * @param[in]  maxSizeBytes 最多读多少字节；0 = 读整个文件
 * @param[out] outputBytes  读到的字节（先清空）
 * @return true = 成功且至少读到 1 字节；false = 打不开、读失败或文件是空的（已打印日志）
 */
bool readFileIntoMemory(const char *filePath, size_t maxSizeBytes, std::vector<uint8_t> &outputBytes);

/**
 * @brief 取路径最后一个 '/' 后面的部分
 * @param[in] filePath 例如 "/userdata/av/aaa.264"
 * @return 例如 "aaa.264"；没有 '/' 时返回整个路径
 */
std::string getFileName(const char *filePath);
