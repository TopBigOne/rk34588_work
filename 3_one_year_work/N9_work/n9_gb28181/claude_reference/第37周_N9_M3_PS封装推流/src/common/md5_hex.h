#pragma once

#include <string>

// MD5 → 32 位小写十六进制；OpenSSL 出错时返回空串
std::string computeMd5Hex(const std::string &text);
