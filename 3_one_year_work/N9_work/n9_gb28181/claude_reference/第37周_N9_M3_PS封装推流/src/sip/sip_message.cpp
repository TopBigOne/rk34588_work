#include "sip/sip_message.h"

#include "common/text_utils.h"

namespace {

// RFC 3261 7.3.3 的简写
std::string expandCompactHeaderName(const std::string &headerName) {
    if (headerName.size() != 1) {
        return headerName;
    }
    switch (std::tolower(static_cast<unsigned char>(headerName[0]))) {
    case 'i':
        return "Call-ID";
    case 'v':
        return "Via";
    case 'f':
        return "From";
    case 't':
        return "To";
    case 'm':
        return "Contact";
    case 'l':
        return "Content-Length";
    case 'c':
        return "Content-Type";
    case 'e':
        return "Content-Encoding";
    case 'k':
        return "Supported";
    case 's':
        return "Subject";
    default:
        return headerName;
    }
}

bool isSameHeaderName(const std::string &left, const std::string &right) {
    return equalsIgnoreCase(expandCompactHeaderName(left), expandCompactHeaderName(right));
}

bool parseStartLine(const std::string &startLine, SipMessage &parsedMessage) {
    if (startsWith(startLine, "SIP/2.0 ")) {
        // 响应：SIP/2.0 401 Unauthorized
        parsedMessage.isRequest = false;
        const size_t codeBegin = 8;
        const size_t codeEnd = startLine.find(' ', codeBegin);
        const std::string codeText = startLine.substr(codeBegin, codeEnd - codeBegin);
        if (!parseIntText(codeText, parsedMessage.statusCode)) {
            return false;
        }
        parsedMessage.reasonPhrase = codeEnd == std::string::npos ? "" : trimSpaces(startLine.substr(codeEnd + 1));
        return true;
    }
    // 请求：MESSAGE sip:34020000001320000001@3402000000 SIP/2.0
    const size_t firstSpace = startLine.find(' ');
    const size_t lastSpace = startLine.rfind(' ');
    if (firstSpace == std::string::npos || lastSpace == firstSpace || startLine.substr(lastSpace + 1) != "SIP/2.0") {
        return false;
    }
    parsedMessage.isRequest = true;
    parsedMessage.method = startLine.substr(0, firstSpace);
    parsedMessage.requestUri = trimSpaces(startLine.substr(firstSpace + 1, lastSpace - firstSpace - 1));
    return !parsedMessage.method.empty() && !parsedMessage.requestUri.empty();
}

} // namespace

std::string SipMessage::getHeader(const std::string &headerName) const {
    for (const auto &[name, value] : headers) {
        if (isSameHeaderName(name, headerName)) {
            return value;
        }
    }
    return {};
}

std::vector<std::string> SipMessage::getAllHeaders(const std::string &headerName) const {
    std::vector<std::string> values;
    for (const auto &[name, value] : headers) {
        if (isSameHeaderName(name, headerName)) {
            values.push_back(value);
        }
    }
    return values;
}

void SipMessage::setHeader(const std::string &headerName, const std::string &headerValue) {
    for (auto &[name, value] : headers) {
        if (isSameHeaderName(name, headerName)) {
            value = headerValue;
            return;
        }
    }
    headers.emplace_back(headerName, headerValue);
}

void SipMessage::addHeader(const std::string &headerName, const std::string &headerValue) {
    headers.emplace_back(headerName, headerValue);
}

int SipMessage::getCSeqNumber() const {
    const std::string cseqValue = getHeader("CSeq");
    int cseqNumber = -1;
    if (!parseIntText(cseqValue.substr(0, cseqValue.find(' ')), cseqNumber)) {
        return -1;
    }
    return cseqNumber;
}

std::string SipMessage::getCSeqMethod() const {
    const std::string cseqValue = getHeader("CSeq");
    const size_t spaceIndex = cseqValue.find(' ');
    return spaceIndex == std::string::npos ? std::string() : trimSpaces(cseqValue.substr(spaceIndex + 1));
}

bool parseSipMessage(const std::string &rawText, SipMessage &parsedMessage) {
    parsedMessage = SipMessage();
    // 头和正文之间是一个空行。按规范是 \r\n\r\n，也兼容只用 \n 的实现
    size_t headerEnd = rawText.find("\r\n\r\n");
    size_t bodyBegin = headerEnd == std::string::npos ? std::string::npos : headerEnd + 4;
    if (headerEnd == std::string::npos) {
        headerEnd = rawText.find("\n\n");
        bodyBegin = headerEnd == std::string::npos ? rawText.size() : headerEnd + 2;
        if (headerEnd == std::string::npos) {
            headerEnd = rawText.size();
        }
    }

    std::vector<std::string> lines;
    size_t lineBegin = 0;
    while (lineBegin < headerEnd) {
        size_t lineEnd = rawText.find('\n', lineBegin);
        if (lineEnd == std::string::npos || lineEnd > headerEnd) {
            lineEnd = headerEnd;
        }
        std::string line = rawText.substr(lineBegin, lineEnd - lineBegin);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        // 以空格 / Tab 开头的是上一行的续行（RFC 3261 7.3.1）
        if (!line.empty() && (line[0] == ' ' || line[0] == '\t') && !lines.empty()) {
            lines.back() += " " + trimSpaces(line);
        } else if (!line.empty()) {
            lines.push_back(line);
        }
        lineBegin = lineEnd + 1;
    }
    if (lines.empty() || !parseStartLine(lines[0], parsedMessage)) {
        return false;
    }
    for (size_t lineIndex = 1; lineIndex < lines.size(); ++lineIndex) {
        const size_t colonIndex = lines[lineIndex].find(':');
        if (colonIndex == std::string::npos) {
            return false;
        }
        parsedMessage.headers.emplace_back(trimSpaces(lines[lineIndex].substr(0, colonIndex)),
                                           trimSpaces(lines[lineIndex].substr(colonIndex + 1)));
    }

    const size_t remainingBytes = bodyBegin < rawText.size() ? rawText.size() - bodyBegin : 0;
    const std::string contentLengthText = parsedMessage.getHeader("Content-Length");
    size_t contentLength = remainingBytes;
    if (!contentLengthText.empty()) {
        if (!parseIntText(contentLengthText, contentLength) || contentLength > remainingBytes) {
            return false;
        }
    }
    if (contentLength > 0) {
        parsedMessage.body = rawText.substr(bodyBegin, contentLength);
    }
    return true;
}

std::string serializeSipMessage(const SipMessage &message) {
    std::string text;
    if (message.isRequest) {
        text = message.method + " " + message.requestUri + " SIP/2.0\r\n";
    } else {
        text = "SIP/2.0 " + std::to_string(message.statusCode) + " " + message.reasonPhrase + "\r\n";
    }
    for (const auto &[name, value] : message.headers) {
        if (!isSameHeaderName(name, "Content-Length")) {
            text += name + ": " + value + "\r\n";
        }
    }
    text += "Content-Length: " + std::to_string(message.body.size()) + "\r\n\r\n";
    text += message.body;
    return text;
}

SipMessage buildSipResponse(const SipMessage &request, int statusCode, const std::string &reasonPhrase) {
    SipMessage response;
    response.isRequest = false;
    response.statusCode = statusCode;
    response.reasonPhrase = reasonPhrase;
    for (const std::string &viaValue : request.getAllHeaders("Via")) {
        response.addHeader("Via", viaValue);
    }
    response.addHeader("From", request.getHeader("From"));
    response.addHeader("To", request.getHeader("To"));
    response.addHeader("Call-ID", request.getHeader("Call-ID"));
    response.addHeader("CSeq", request.getHeader("CSeq"));
    return response;
}

std::string getHeaderParameter(const std::string &headerValue, const std::string &parameterName) {
    // 参数在 > 后面（有尖括号时）；没尖括号时整串都可能带参数
    const size_t angleEnd = headerValue.find('>');
    size_t searchBegin = angleEnd == std::string::npos ? 0 : angleEnd + 1;
    while (true) {
        const size_t semicolonIndex = headerValue.find(';', searchBegin);
        if (semicolonIndex == std::string::npos) {
            return {};
        }
        const size_t nextSemicolon = headerValue.find(';', semicolonIndex + 1);
        const std::string parameterText = headerValue.substr(semicolonIndex + 1, nextSemicolon - semicolonIndex - 1);
        const size_t equalIndex = parameterText.find('=');
        const std::string name = trimSpaces(parameterText.substr(0, equalIndex));
        if (equalsIgnoreCase(name, parameterName)) {
            return equalIndex == std::string::npos ? std::string() : trimSpaces(parameterText.substr(equalIndex + 1));
        }
        searchBegin = semicolonIndex + 1;
    }
}

std::string getSipUriUser(const std::string &headerValueOrUri) {
    const size_t schemeIndex = headerValueOrUri.find("sip:");
    if (schemeIndex == std::string::npos) {
        return {};
    }
    const size_t userBegin = schemeIndex + 4;
    const size_t atIndex = headerValueOrUri.find('@', userBegin);
    if (atIndex == std::string::npos) {
        return {};
    }
    return headerValueOrUri.substr(userBegin, atIndex - userBegin);
}
