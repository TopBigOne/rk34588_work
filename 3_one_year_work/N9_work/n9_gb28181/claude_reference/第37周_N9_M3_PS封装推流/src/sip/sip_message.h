#pragma once

#include <string>
#include <utility>
#include <vector>

struct SipMessage {
    bool isRequest = false;
    std::string method;       // 请求才有：REGISTER、MESSAGE、INVITE……
    std::string requestUri;   // 请求才有
    int statusCode = 0;       // 响应才有
    std::string reasonPhrase; // 响应才有
    std::vector<std::pair<std::string, std::string>> headers; // 保持收到 / 加入时的顺序
    std::string body;

    // 名字不区分大小写，也认简写（i = Call-ID、v = Via……）；没有返回空串
    std::string getHeader(const std::string &headerName) const;
    std::vector<std::string> getAllHeaders(const std::string &headerName) const; // Via 可能有多条
    void setHeader(const std::string &headerName, const std::string &headerValue); // 有就改第一条，没有就加到末尾
    void addHeader(const std::string &headerName, const std::string &headerValue);

    std::string getCallId() const { return getHeader("Call-ID"); }
    int getCSeqNumber() const;         // "2 REGISTER" → 2；解析不了返回 -1
    std::string getCSeqMethod() const; // "2 REGISTER" → "REGISTER"
};

// 一个 UDP 包 = 一条报文。正文按 Content-Length 截；Content-Length 比剩下的字节多（包被截断）返回 false
bool parseSipMessage(const std::string &rawText, SipMessage &parsedMessage);

// 自动补 Content-Length（消息里原有的 Content-Length 忽略）
std::string serializeSipMessage(const SipMessage &message);

// 按请求生成响应：抄 Via（全部、按顺序）、From、To、Call-ID、CSeq。To 的 tag 由调用方按需加
SipMessage buildSipResponse(const SipMessage &request, int statusCode, const std::string &reasonPhrase);

// "<sip:a@b>;tag=abc;expires=60" 里取 tag → "abc"；没有返回空串
std::string getHeaderParameter(const std::string &headerValue, const std::string &parameterName);

// "<sip:34020000002000000001@3402000000>;tag=x" 或 "sip:3402...@1.2.3.4:5060" → "3402..."
std::string getSipUriUser(const std::string &headerValueOrUri);
