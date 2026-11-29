#include "webrtc/sdp_text.h"

#include <cstdint>
#include <cstdio>

namespace {

void appendUtf8(uint32_t codePoint, std::string &output) {
    if (codePoint < 0x80) {
        output += static_cast<char>(codePoint);
    } else if (codePoint < 0x800) {
        output += static_cast<char>(0xC0 | (codePoint >> 6));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        output += static_cast<char>(0xE0 | (codePoint >> 12));
        output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    }
}

int parseHexDigit(char hexChar) {
    if (hexChar >= '0' && hexChar <= '9') {
        return hexChar - '0';
    }
    if (hexChar >= 'a' && hexChar <= 'f') {
        return hexChar - 'a' + 10;
    }
    if (hexChar >= 'A' && hexChar <= 'F') {
        return hexChar - 'A' + 10;
    }
    return -1;
}

size_t skipJsonWhitespace(const std::string &text, size_t position) {
    while (position < text.size() &&
           (text[position] == ' ' || text[position] == '\t' || text[position] == '\r' || text[position] == '\n')) {
        ++position;
    }
    return position;
}

// position 指向开头的引号；成功时 endPosition 是结尾引号后面一个字符
bool readJsonString(const std::string &text, size_t position, std::string &outputValue, size_t &endPosition) {
    if (position >= text.size() || text[position] != '"') {
        return false;
    }
    outputValue.clear();
    for (size_t index = position + 1; index < text.size(); ++index) {
        const char currentChar = text[index];
        if (currentChar == '"') {
            endPosition = index + 1;
            return true;
        }
        if (currentChar != '\\') {
            outputValue += currentChar;
            continue;
        }
        if (++index >= text.size()) {
            return false;
        }
        switch (text[index]) {
        case '"': outputValue += '"'; break;
        case '\\': outputValue += '\\'; break;
        case '/': outputValue += '/'; break;
        case 'b': outputValue += '\b'; break;
        case 'f': outputValue += '\f'; break;
        case 'n': outputValue += '\n'; break;
        case 'r': outputValue += '\r'; break;
        case 't': outputValue += '\t'; break;
        case 'u': {
            if (index + 4 >= text.size()) {
                return false;
            }
            uint32_t codePoint = 0;
            for (int digitIndex = 1; digitIndex <= 4; ++digitIndex) {
                const int digitValue = parseHexDigit(text[index + digitIndex]);
                if (digitValue < 0) {
                    return false;
                }
                codePoint = codePoint * 16 + static_cast<uint32_t>(digitValue);
            }
            appendUtf8(codePoint, outputValue); // SDP 是 ASCII，不处理代理对
            index += 4;
            break;
        }
        default: return false;
        }
    }
    return false;
}

} // namespace

std::string escapeJsonString(const std::string &text) {
    std::string escapedText;
    escapedText.reserve(text.size() + 64);
    for (const char currentChar : text) {
        switch (currentChar) {
        case '"': escapedText += "\\\""; break;
        case '\\': escapedText += "\\\\"; break;
        case '\n': escapedText += "\\n"; break;
        case '\r': escapedText += "\\r"; break;
        case '\t': escapedText += "\\t"; break;
        default:
            if (static_cast<unsigned char>(currentChar) < 0x20) {
                char unicodeEscape[8];
                std::snprintf(unicodeEscape, sizeof(unicodeEscape), "\\u%04x", currentChar);
                escapedText += unicodeEscape;
            } else {
                escapedText += currentChar;
            }
        }
    }
    return escapedText;
}

bool findJsonStringField(const std::string &jsonText, const std::string &fieldName, std::string &outputValue) {
    // 只认顶层的 "key": "value"；按顺序扫每个字符串，是 key 且后面跟冒号和字符串就取出来
    size_t position = 0;
    while (true) {
        position = jsonText.find('"', position);
        if (position == std::string::npos) {
            return false;
        }
        std::string keyText;
        size_t afterKey = 0;
        if (!readJsonString(jsonText, position, keyText, afterKey)) {
            return false;
        }
        size_t afterColon = skipJsonWhitespace(jsonText, afterKey);
        if (afterColon < jsonText.size() && jsonText[afterColon] == ':') {
            const size_t valueStart = skipJsonWhitespace(jsonText, afterColon + 1);
            std::string valueText;
            size_t afterValue = 0;
            const bool isStringValue = readJsonString(jsonText, valueStart, valueText, afterValue);
            if (keyText == fieldName && isStringValue) {
                outputValue = valueText;
                return true;
            }
            position = isStringValue ? afterValue : valueStart;
        } else {
            position = afterKey;
        }
    }
}

std::string convertDescriptionToJsonLine(const SessionDescriptionText &description) {
    return "{\"type\":\"" + escapeJsonString(description.type) + "\",\"sdp\":\"" + escapeJsonString(description.sdp) +
           "\"}";
}

bool parseDescriptionFromJsonLine(const std::string &jsonLine, SessionDescriptionText &outputDescription) {
    SessionDescriptionText parsedDescription;
    if (!findJsonStringField(jsonLine, "type", parsedDescription.type) ||
        !findJsonStringField(jsonLine, "sdp", parsedDescription.sdp)) {
        return false;
    }
    if (parsedDescription.sdp.rfind("v=0", 0) != 0) {
        return false;
    }
    outputDescription = parsedDescription;
    return true;
}

std::string normalizeSdpLineEndings(const std::vector<std::string> &sdpLines) {
    std::string sdp;
    for (std::string line : sdpLines) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
            line.pop_back();
        }
        if (!line.empty()) {
            sdp += line + "\r\n";
        }
    }
    return sdp;
}

int countSdpCandidateLines(const std::string &sdp) {
    int candidateCount = 0;
    size_t position = 0;
    while ((position = sdp.find("a=candidate:", position)) != std::string::npos) {
        ++candidateCount;
        position += 12;
    }
    return candidateCount;
}

std::string buildH264FmtpFromSps(const std::vector<uint8_t> &sps) {
    if (sps.size() < 4) {
        return "";
    }
    const uint8_t profileIdc = sps[1];
    uint8_t constraintFlags = sps[2];
    // 浏览器只认 RFC 6184 表里那几种组合（Chrome：api/video_codecs/h264_profile_level_id.cc 的 kProfilePatterns）。
    // High（0x64）只认约束字节 00（High）或 0c（Constrained High）；MPP 的 SPS 里 constraint_set3 = 1（0x10），
    // 原样写 641028 会被当成“不认识的 profile”而协商失败（2026-11-29 板子实测 SPS 是 64 10 28）。
    // constraint_set3 对 High 没有含义（只对 Baseline/Main/Extended 有），去掉它不改变码流能不能解
    if (profileIdc == 0x64) {
        constraintFlags = (constraintFlags & 0x0C) == 0x0C ? 0x0C : 0x00;
    }
    char profileLevelId[8];
    std::snprintf(profileLevelId, sizeof(profileLevelId), "%02x%02x%02x", profileIdc, constraintFlags, sps[3]);
    // packetization-mode=1：允许 FU-A 分片（一个 NAL 拆成多个 RTP 包），1080p 的 I 帧必须要
    // level-asymmetry-allowed=1：允许两端 level 不一样（浏览器解码能力比我们编的高也能协商成功）
    return std::string("profile-level-id=") + profileLevelId + ";packetization-mode=1;level-asymmetry-allowed=1";
}
