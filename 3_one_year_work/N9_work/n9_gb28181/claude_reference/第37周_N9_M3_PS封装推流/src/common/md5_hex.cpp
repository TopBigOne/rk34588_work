#include "common/md5_hex.h"

#include <openssl/evp.h>

std::string computeMd5Hex(const std::string &text) {
    unsigned char digestBytes[EVP_MAX_MD_SIZE];
    unsigned int digestLength = 0;
    // 用 EVP_Digest 不用 MD5()：板子是 OpenSSL 1.1，Mac 是 3.x，MD5() 在 3.x 标了废弃，编译会有警告
    if (EVP_Digest(text.data(), text.size(), digestBytes, &digestLength, EVP_md5(), nullptr) != 1) {
        return {};
    }
    static const char kHexDigits[] = "0123456789abcdef";
    std::string hexText;
    hexText.reserve(digestLength * 2);
    for (unsigned int i = 0; i < digestLength; ++i) {
        hexText.push_back(kHexDigits[digestBytes[i] >> 4]);
        hexText.push_back(kHexDigits[digestBytes[i] & 0x0F]);
    }
    return hexText;
}
