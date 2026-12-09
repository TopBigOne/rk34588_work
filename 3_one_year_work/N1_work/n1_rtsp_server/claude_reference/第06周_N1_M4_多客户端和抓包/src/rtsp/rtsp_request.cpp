#include "rtsp/rtsp_request.h"

#include <cctype>
#include <cstdlib>

// 头部分（请求行 + 所有头）最长 8 KB，超过还没看到空行就当成坏请求，免得一直攒内存
static constexpr size_t kMaxHeaderBytes = 8 * 1024;

std::string RtspRequest::findHeader(const std::string &lowerCaseName) const {
    const auto headerIterator = headers.find(lowerCaseName);
    return headerIterator == headers.end() ? std::string() : headerIterator->second;
}

const char *getRtspMethodName(RtspMethod method) {
    switch (method) {
    case RtspMethod::Options:
        return "OPTIONS";
    case RtspMethod::Describe:
        return "DESCRIBE";
    case RtspMethod::Setup:
        return "SETUP";
    case RtspMethod::Play:
        return "PLAY";
    case RtspMethod::Teardown:
        return "TEARDOWN";
    case RtspMethod::Unknown:
        break;
    }
    return "UNKNOWN";
}

/**
 * @brief 方法原文 → 枚举（区分大小写，RFC 2326 第 6.1 节规定方法名区分大小写）
 * @param[in] methodText 例如 "SETUP"
 * @return 对应的枚举；不认识返回 Unknown
 */
static RtspMethod parseRtspMethod(const std::string &methodText) {
    if (methodText == "OPTIONS") {
        return RtspMethod::Options;
    }
    if (methodText == "DESCRIBE") {
        return RtspMethod::Describe;
    }
    if (methodText == "SETUP") {
        return RtspMethod::Setup;
    }
    if (methodText == "PLAY") {
        return RtspMethod::Play;
    }
    if (methodText == "TEARDOWN") {
        return RtspMethod::Teardown;
    }
    return RtspMethod::Unknown;
}

/**
 * @brief 去掉两边的空格和制表符
 * @param[in] text 原文
 * @return 去掉后的文本
 */
static std::string trimSpaces(const std::string &text) {
    size_t beginIndex = 0;
    size_t endIndex = text.size();
    while (beginIndex < endIndex && (text[beginIndex] == ' ' || text[beginIndex] == '\t')) {
        ++beginIndex;
    }
    while (endIndex > beginIndex && (text[endIndex - 1] == ' ' || text[endIndex - 1] == '\t')) {
        --endIndex;
    }
    return text.substr(beginIndex, endIndex - beginIndex);
}

RequestParseResult parseRtspRequest(const std::string &receivedText, RtspRequest &outputRequest,
                                    size_t &consumedBytes) {
    // 第 1 步 找空行：头部分到 \r\n\r\n 为止
    const size_t headerEndIndex = receivedText.find("\r\n\r\n");
    if (headerEndIndex == std::string::npos) {
        return receivedText.size() > kMaxHeaderBytes ? RequestParseResult::Malformed
                                                     : RequestParseResult::NeedMoreData;
    }

    // 第 2 步 请求行：方法 空格 URL 空格 版本
    RtspRequest request;
    const size_t requestLineEndIndex = receivedText.find("\r\n");
    const std::string requestLine = receivedText.substr(0, requestLineEndIndex);
    const size_t firstSpaceIndex = requestLine.find(' ');
    const size_t secondSpaceIndex =
        firstSpaceIndex == std::string::npos ? std::string::npos : requestLine.find(' ', firstSpaceIndex + 1);
    if (secondSpaceIndex == std::string::npos) {
        return RequestParseResult::Malformed;
    }
    request.methodText = requestLine.substr(0, firstSpaceIndex);
    request.url = requestLine.substr(firstSpaceIndex + 1, secondSpaceIndex - firstSpaceIndex - 1);
    request.version = requestLine.substr(secondSpaceIndex + 1);
    request.method = parseRtspMethod(request.methodText);
    if (request.version.rfind("RTSP/", 0) != 0) {
        return RequestParseResult::Malformed;
    }

    // 第 3 步 每个头一行，“名字: 值”。名字不区分大小写，统一转小写存
    size_t lineStartIndex = requestLineEndIndex + 2;
    while (lineStartIndex < headerEndIndex) {
        size_t lineEndIndex = receivedText.find("\r\n", lineStartIndex);
        const std::string headerLine = receivedText.substr(lineStartIndex, lineEndIndex - lineStartIndex);
        lineStartIndex = lineEndIndex + 2;
        const size_t colonIndex = headerLine.find(':');
        if (colonIndex == std::string::npos) {
            continue; // 不认识的行跳过，不当成坏请求
        }
        std::string headerName = trimSpaces(headerLine.substr(0, colonIndex));
        for (char &headerChar : headerName) {
            headerChar = static_cast<char>(std::tolower(static_cast<unsigned char>(headerChar)));
        }
        request.headers[headerName] = trimSpaces(headerLine.substr(colonIndex + 1));
    }

    const std::string cseqText = request.findHeader("cseq");
    if (!cseqText.empty()) {
        request.cseq = std::atoi(cseqText.c_str());
    }

    // 第 4 步 有 Content-Length 就再等正文收全
    const size_t bodyStartIndex = headerEndIndex + 4;
    const std::string contentLengthText = request.findHeader("content-length");
    const size_t bodySizeBytes = contentLengthText.empty() ? 0 : std::strtoul(contentLengthText.c_str(), nullptr, 10);
    if (receivedText.size() < bodyStartIndex + bodySizeBytes) {
        return RequestParseResult::NeedMoreData;
    }
    request.body = receivedText.substr(bodyStartIndex, bodySizeBytes);

    outputRequest = std::move(request);
    consumedBytes = bodyStartIndex + bodySizeBytes;
    return RequestParseResult::Complete;
}
