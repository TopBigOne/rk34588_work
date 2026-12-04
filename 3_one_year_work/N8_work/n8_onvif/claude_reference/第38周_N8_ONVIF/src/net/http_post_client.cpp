#include "net/http_post_client.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"
#include "common/time_utils.h"

static const char *kTag = "HttpPost";

namespace {

std::string toLowerCase(std::string text) {
    for (char &character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

// 在头部里找某一行的值（名字不区分大小写），没有返回空串
std::string findHeaderValue(const std::string &headerText, const std::string &headerName) {
    const std::string lowerHeaders = toLowerCase(headerText);
    const std::string needle = "\r\n" + toLowerCase(headerName) + ":";
    const size_t position = lowerHeaders.find(needle);
    if (position == std::string::npos) {
        return "";
    }
    size_t valueStart = position + needle.size();
    const size_t valueEnd = headerText.find("\r\n", valueStart);
    while (valueStart < valueEnd && headerText[valueStart] == ' ') {
        ++valueStart;
    }
    return headerText.substr(valueStart, valueEnd - valueStart);
}

// chunked：每块是“十六进制长度\r\n数据\r\n”，长度 0 的块表示结束
bool decodeChunkedBody(const std::string &chunkedText, std::string &decodedBody) {
    size_t position = 0;
    while (true) {
        const size_t lineEnd = chunkedText.find("\r\n", position);
        if (lineEnd == std::string::npos) {
            return false;
        }
        const size_t chunkSizeBytes = std::strtoul(chunkedText.substr(position, lineEnd - position).c_str(), nullptr, 16);
        if (chunkSizeBytes == 0) {
            return true;
        }
        if (lineEnd + 2 + chunkSizeBytes > chunkedText.size()) {
            return false;
        }
        decodedBody.append(chunkedText, lineEnd + 2, chunkSizeBytes);
        position = lineEnd + 2 + chunkSizeBytes + 2;
    }
}

// 带超时的 connect：先设成非阻塞，connect 返回 EINPROGRESS 后用 poll 等可写，再查 SO_ERROR
int connectWithTimeout(const HttpUrl &url, int timeoutMs) {
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *addressList = nullptr;
    if (getaddrinfo(url.host.c_str(), std::to_string(url.port).c_str(), &hints, &addressList) != 0 || !addressList) {
        LOGE(kTag, "解析不了地址 %s", url.host.c_str());
        return -1;
    }
    const int socketFd = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(socketFd, F_SETFL, fcntl(socketFd, F_GETFL) | O_NONBLOCK);
    int connectResult = connect(socketFd, addressList->ai_addr, addressList->ai_addrlen);
    freeaddrinfo(addressList);
    if (connectResult != 0 && errno == EINPROGRESS) {
        pollfd pollEntry = {socketFd, POLLOUT, 0};
        int socketError = 0;
        socklen_t errorLength = sizeof(socketError);
        if (poll(&pollEntry, 1, timeoutMs) == 1 && getsockopt(socketFd, SOL_SOCKET, SO_ERROR, &socketError, &errorLength) == 0) {
            connectResult = socketError == 0 ? 0 : -1;
            errno = socketError;
        } else {
            errno = ETIMEDOUT;
        }
    }
    if (connectResult != 0) {
        LOGE(kTag, "连不上 %s:%d：%s", url.host.c_str(), url.port, strerror(errno));
        close(socketFd);
        return -1;
    }
    fcntl(socketFd, F_SETFL, fcntl(socketFd, F_GETFL) & ~O_NONBLOCK);
    return socketFd;
}

} // namespace

bool parseHttpUrl(const std::string &url, HttpUrl &parsedUrl) {
    const std::string kScheme = "http://";
    if (url.rfind(kScheme, 0) != 0) {
        return false;
    }
    const size_t hostStart = kScheme.size();
    const size_t pathStart = url.find('/', hostStart);
    const std::string hostAndPort = url.substr(hostStart, pathStart == std::string::npos ? std::string::npos : pathStart - hostStart);
    parsedUrl.path = pathStart == std::string::npos ? "/" : url.substr(pathStart);
    const size_t colonPosition = hostAndPort.find(':');
    parsedUrl.host = hostAndPort.substr(0, colonPosition);
    parsedUrl.port = colonPosition == std::string::npos ? 80 : std::atoi(hostAndPort.c_str() + colonPosition + 1);
    return !parsedUrl.host.empty() && parsedUrl.port > 0;
}

bool parseHttpResponse(const std::string &responseText, HttpResponse &parsedResponse) {
    // 状态行 "HTTP/1.1 200 OK"
    if (responseText.rfind("HTTP/1.", 0) != 0) {
        return false;
    }
    const size_t headerEnd = responseText.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        return false;
    }
    parsedResponse.statusCode = std::atoi(responseText.c_str() + responseText.find(' ') + 1);
    const std::string headerText = responseText.substr(0, headerEnd + 2);
    const std::string rawBody = responseText.substr(headerEnd + 4);
    parsedResponse.body.clear();
    if (toLowerCase(findHeaderValue(headerText, "Transfer-Encoding")) == "chunked") {
        return decodeChunkedBody(rawBody, parsedResponse.body);
    }
    const std::string contentLengthText = findHeaderValue(headerText, "Content-Length");
    if (!contentLengthText.empty()) {
        const size_t contentLength = std::strtoul(contentLengthText.c_str(), nullptr, 10);
        if (rawBody.size() < contentLength) {
            return false; // 没收全
        }
        parsedResponse.body = rawBody.substr(0, contentLength);
        return true;
    }
    parsedResponse.body = rawBody; // 没有长度：以连接关闭为结束（我们发了 Connection: close）
    return true;
}

int HttpPostClient::post(const std::string &url, const std::string &contentType, const std::string &requestBody,
                         std::string &responseBody) {
    HttpUrl parsedUrl;
    if (!parseHttpUrl(url, parsedUrl)) {
        LOGE(kTag, "不支持的地址：%s", url.c_str());
        return -1;
    }
    const int socketFd = connectWithTimeout(parsedUrl, timeoutMs);
    if (socketFd < 0) {
        return -1;
    }
    // 第 1 步 发请求。Connection: close：对方发完就关连接，我们读到 EOF 就知道收全了
    const std::string requestText = "POST " + parsedUrl.path + " HTTP/1.1\r\nHost: " + parsedUrl.host + ":" +
                                    std::to_string(parsedUrl.port) + "\r\nContent-Type: " + contentType +
                                    "\r\nContent-Length: " + std::to_string(requestBody.size()) +
                                    "\r\nConnection: close\r\n\r\n" + requestBody;
    size_t sentBytes = 0;
    while (sentBytes < requestText.size()) {
        const ssize_t sendResult = send(socketFd, requestText.data() + sentBytes, requestText.size() - sentBytes, 0);
        if (sendResult <= 0) {
            LOGE(kTag, "发送失败：%s", strerror(errno));
            close(socketFd);
            return -1;
        }
        sentBytes += static_cast<size_t>(sendResult);
    }
    // 第 2 步 读到对方关连接（或超时）
    std::string responseText;
    char receiveBuffer[8192];
    const int64_t deadlineUs = getSteadyTimeUs() + int64_t{timeoutMs} * 1000;
    while (true) {
        const int leftMs = static_cast<int>((deadlineUs - getSteadyTimeUs()) / 1000);
        pollfd pollEntry = {socketFd, POLLIN, 0};
        if (leftMs <= 0 || poll(&pollEntry, 1, leftMs) != 1) {
            LOGE(kTag, "%d ms 内没收完响应（已收 %zu 字节）", timeoutMs, responseText.size());
            close(socketFd);
            return -1;
        }
        const ssize_t receivedBytes = recv(socketFd, receiveBuffer, sizeof(receiveBuffer), 0);
        if (receivedBytes <= 0) {
            break;
        }
        responseText.append(receiveBuffer, static_cast<size_t>(receivedBytes));
    }
    close(socketFd);
    HttpResponse parsedResponse;
    if (!parseHttpResponse(responseText, parsedResponse)) {
        LOGE(kTag, "响应格式不对（%zu 字节）", responseText.size());
        return -1;
    }
    responseBody = parsedResponse.body;
    return parsedResponse.statusCode;
}
