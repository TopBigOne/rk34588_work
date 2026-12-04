#include "sip/sip_digest_auth.h"

#include "common/md5_hex.h"
#include "common/text_utils.h"

std::map<std::string, std::string> parseDigestParameters(const std::string &headerValue) {
    std::map<std::string, std::string> parameters;
    size_t position = 0;
    const std::string trimmedValue = trimSpaces(headerValue);
    if (equalsIgnoreCase(trimmedValue.substr(0, 7), "Digest ")) {
        position = 7;
    }
    while (position < trimmedValue.size()) {
        while (position < trimmedValue.size() && (trimmedValue[position] == ' ' || trimmedValue[position] == ',')) {
            ++position;
        }
        const size_t equalIndex = trimmedValue.find('=', position);
        if (equalIndex == std::string::npos) {
            break;
        }
        const std::string name = toLowerAscii(trimSpaces(trimmedValue.substr(position, equalIndex - position)));
        size_t valueBegin = equalIndex + 1;
        std::string value;
        if (valueBegin < trimmedValue.size() && trimmedValue[valueBegin] == '"') {
            // 带引号的值里可能有逗号（qop="auth,auth-int"），要找配对的引号
            const size_t quoteEnd = trimmedValue.find('"', valueBegin + 1);
            const size_t valueEnd = quoteEnd == std::string::npos ? trimmedValue.size() : quoteEnd;
            value = trimmedValue.substr(valueBegin + 1, valueEnd - valueBegin - 1);
            position = valueEnd + 1;
        } else {
            const size_t commaIndex = trimmedValue.find(',', valueBegin);
            const size_t valueEnd = commaIndex == std::string::npos ? trimmedValue.size() : commaIndex;
            value = trimSpaces(trimmedValue.substr(valueBegin, valueEnd - valueBegin));
            position = valueEnd;
        }
        parameters[name] = value;
    }
    return parameters;
}

bool parseDigestChallenge(const std::string &wwwAuthenticateValue, DigestChallenge &challenge) {
    if (!equalsIgnoreCase(trimSpaces(wwwAuthenticateValue).substr(0, 7), "Digest ")) {
        return false;
    }
    std::map<std::string, std::string> parameters = parseDigestParameters(wwwAuthenticateValue);
    challenge = DigestChallenge();
    challenge.realm = parameters["realm"];
    challenge.nonce = parameters["nonce"];
    challenge.algorithm = parameters["algorithm"];
    challenge.qop = parameters["qop"];
    challenge.opaque = parameters["opaque"];
    return !challenge.nonce.empty() && (challenge.algorithm.empty() || equalsIgnoreCase(challenge.algorithm, "MD5"));
}

bool isQopAuthOffered(const DigestChallenge &challenge) {
    size_t position = 0;
    while (position <= challenge.qop.size()) {
        const size_t commaIndex = challenge.qop.find(',', position);
        const size_t tokenEnd = commaIndex == std::string::npos ? challenge.qop.size() : commaIndex;
        if (equalsIgnoreCase(trimSpaces(challenge.qop.substr(position, tokenEnd - position)), "auth")) {
            return true;
        }
        if (commaIndex == std::string::npos) {
            break;
        }
        position = commaIndex + 1;
    }
    return false;
}

std::string computeDigestResponse(const DigestChallenge &challenge, const std::string &method, const std::string &uri,
                                  const std::string &userName, const std::string &password,
                                  const std::string &clientNonce, const std::string &nonceCount) {
    const std::string ha1 = computeMd5Hex(userName + ":" + challenge.realm + ":" + password);
    const std::string ha2 = computeMd5Hex(method + ":" + uri);
    if (isQopAuthOffered(challenge)) {
        return computeMd5Hex(ha1 + ":" + challenge.nonce + ":" + nonceCount + ":" + clientNonce + ":auth:" + ha2);
    }
    return computeMd5Hex(ha1 + ":" + challenge.nonce + ":" + ha2);
}

std::string buildAuthorizationHeader(const DigestChallenge &challenge, const std::string &uri,
                                     const std::string &userName, const std::string &response,
                                     const std::string &clientNonce, const std::string &nonceCount) {
    std::string headerValue = "Digest username=\"" + userName + "\", realm=\"" + challenge.realm + "\", nonce=\"" +
                              challenge.nonce + "\", uri=\"" + uri + "\", response=\"" + response +
                              "\", algorithm=MD5";
    if (isQopAuthOffered(challenge)) {
        // qop、nc 不加引号（RFC 2617 3.2.2 的语法）
        headerValue += ", qop=auth, nc=" + nonceCount + ", cnonce=\"" + clientNonce + "\"";
    }
    if (!challenge.opaque.empty()) {
        headerValue += ", opaque=\"" + challenge.opaque + "\"";
    }
    return headerValue;
}
