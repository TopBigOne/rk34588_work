#include "onvif/ws_security_token.h"

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include "common/time_utils.h"

std::string encodeBase64(const std::vector<uint8_t> &bytes) {
    std::string encodedText(4 * ((bytes.size() + 2) / 3) + 1, '\0');
    const int encodedLength = EVP_EncodeBlock(reinterpret_cast<unsigned char *>(&encodedText[0]), bytes.data(),
                                              static_cast<int>(bytes.size()));
    encodedText.resize(static_cast<size_t>(encodedLength));
    return encodedText;
}

bool decodeBase64(const std::string &text, std::vector<uint8_t> &bytes) {
    if (text.size() % 4 != 0) {
        return false;
    }
    bytes.resize(text.size() / 4 * 3);
    const int decodedLength = EVP_DecodeBlock(bytes.data(), reinterpret_cast<const unsigned char *>(text.data()),
                                              static_cast<int>(text.size()));
    if (decodedLength < 0) {
        return false;
    }
    // EVP_DecodeBlock 不管末尾的 '=' 填充，按 3 的倍数输出：要自己减掉
    size_t paddingCount = 0;
    for (size_t index = text.size(); index > 0 && text[index - 1] == '='; --index) {
        ++paddingCount;
    }
    bytes.resize(static_cast<size_t>(decodedLength) - paddingCount);
    return true;
}

std::string computePasswordDigest(const std::vector<uint8_t> &nonceBytes, const std::string &createdUtc,
                                  const std::string &password) {
    std::vector<uint8_t> digestInput(nonceBytes);
    digestInput.insert(digestInput.end(), createdUtc.begin(), createdUtc.end());
    digestInput.insert(digestInput.end(), password.begin(), password.end());
    std::vector<uint8_t> sha1Bytes(SHA_DIGEST_LENGTH);
    SHA1(digestInput.data(), digestInput.size(), sha1Bytes.data());
    return encodeBase64(sha1Bytes);
}

UsernameToken makeUsernameToken(const std::string &userName, const std::string &password, int64_t deviceClockOffsetSeconds) {
    std::vector<uint8_t> nonceBytes(16);
    RAND_bytes(nonceBytes.data(), static_cast<int>(nonceBytes.size())); // 每次请求一个新的随机 nonce，防重放
    UsernameToken token;
    token.userName = userName;
    token.nonceBase64 = encodeBase64(nonceBytes);
    token.createdUtc = formatUtcTime(getUnixTimeSeconds() + deviceClockOffsetSeconds);
    token.passwordDigestBase64 = computePasswordDigest(nonceBytes, token.createdUtc, password);
    return token;
}
