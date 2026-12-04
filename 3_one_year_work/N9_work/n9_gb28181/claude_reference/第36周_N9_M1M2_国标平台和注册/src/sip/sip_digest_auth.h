#pragma once

#include <map>
#include <string>

struct DigestChallenge { // 来自 401 的 WWW-Authenticate
    std::string realm;
    std::string nonce;
    std::string algorithm; // 只支持 MD5（空 = MD5）
    std::string qop;       // 空 = 老式（RFC 2069）；含 auth 时按 RFC 2617 带 nc、cnonce
    std::string opaque;
};

// "Digest realm=\"x\", nonce=\"y\", qop=auth" → {realm: x, nonce: y, qop: auth}；键转小写
std::map<std::string, std::string> parseDigestParameters(const std::string &headerValue);

bool parseDigestChallenge(const std::string &wwwAuthenticateValue, DigestChallenge &challenge);

bool isQopAuthOffered(const DigestChallenge &challenge); // qop 列表里有 auth

// HA1 = MD5(用户名:realm:密码)，HA2 = MD5(方法:uri)
// 没 qop：response = MD5(HA1:nonce:HA2)
// 有 qop=auth：response = MD5(HA1:nonce:nc:cnonce:auth:HA2)；clientNonce、nonceCount 只在这种情况下用
std::string computeDigestResponse(const DigestChallenge &challenge, const std::string &method, const std::string &uri,
                                  const std::string &userName, const std::string &password,
                                  const std::string &clientNonce, const std::string &nonceCount);

std::string buildAuthorizationHeader(const DigestChallenge &challenge, const std::string &uri,
                                     const std::string &userName, const std::string &response,
                                     const std::string &clientNonce, const std::string &nonceCount);
