// WS-Security UsernameToken（PasswordDigest）：ONVIF 鉴权用的。
// PasswordDigest = Base64( SHA1( nonce 原始字节 + Created 字符串 + 密码 ) )；报文里的 Nonce = Base64(nonce 原始字节)。
// 注意 nonce 用的是“解码后的原始字节”，不是 Base64 字符串（WS-Security UsernameToken Profile 1.0 第 3.1 节，推断，未对原文）
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct UsernameToken {
    std::string userName;
    std::string nonceBase64;
    std::string createdUtc;            // "2026-11-29T13:45:00Z"，按设备的时钟算
    std::string passwordDigestBase64;
};

std::string encodeBase64(const std::vector<uint8_t> &bytes);
bool decodeBase64(const std::string &text, std::vector<uint8_t> &bytes);
std::string computePasswordDigest(const std::vector<uint8_t> &nonceBytes, const std::string &createdUtc,
                                  const std::string &password);
// deviceClockOffsetSeconds = 设备时间 − 本机时间（GetSystemDateAndTime 算出来的）：Created 要用设备的时钟，否则设备可能拒绝
UsernameToken makeUsernameToken(const std::string &userName, const std::string &password, int64_t deviceClockOffsetSeconds);
