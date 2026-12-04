// 手写的 HTTP/1.1 POST（板子根文件系统里没有 libcurl.so，2026-11-29 adb shell ls 实测）。
// SOAP 调用就是：连上 → 发一次 POST → 读到对方关连接 → 拆出状态码和正文。只支持 http://，不支持 https
#pragma once

#include <string>

struct HttpUrl {
    std::string host;
    int port = 80;
    std::string path = "/";
};

struct HttpResponse {
    int statusCode = -1;
    std::string body;
};

// "http://192.168.1.64:8080/onvif/device_service" → host、port、path。不是 http:// 开头返回 false
bool parseHttpUrl(const std::string &url, HttpUrl &parsedUrl);
// 收到的完整 HTTP 响应文本 → 状态码 + 正文（正文支持 Content-Length 和 chunked 两种）。格式不对返回 false
bool parseHttpResponse(const std::string &responseText, HttpResponse &parsedResponse);

class HttpPostClient {
public:
    explicit HttpPostClient(int requestedTimeoutMs) : timeoutMs(requestedTimeoutMs) {}
    // 返回 HTTP 状态码；连不上、超时、响应格式不对返回 -1（原因打日志）
    int post(const std::string &url, const std::string &contentType, const std::string &requestBody,
             std::string &responseBody);

private:
    const int timeoutMs;
};
