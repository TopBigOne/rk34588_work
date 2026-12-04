#include "net/http_server.h"

#include <cstdio>
#include <cstring>
#include <sys/stat.h>

#include "common/file_ptr.h"
#include "common/log.h"

static const char *const kTag = "HttpServer";

namespace {

constexpr int kAcceptPollTimeoutMs = 200;    // 隔多久看一次 isRunning
constexpr int kRequestHeaderTimeoutMs = 5000; // 连上来 5 秒不发完请求头就关掉
constexpr size_t kMaxRequestHeaderBytes = 8192;
constexpr int kClientSendTimeoutMs = 5000; // 客户端 5 秒一个字节都不收（窗口满），就当它死了

const char *getStatusText(int statusCode) {
    switch (statusCode) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    default: return "Error";
    }
}

const char *getContentTypeByExtension(const std::string &filePath) {
    static const std::pair<const char *, const char *> kTypes[] = {
        {".html", "text/html; charset=utf-8"},
        {".js", "application/javascript; charset=utf-8"},
        {".css", "text/css; charset=utf-8"},
        {".m3u8", "application/vnd.apple.mpegurl"}, // RFC 8216 第 4 节的 MIME 类型
        {".ts", "video/mp2t"},
        {".flv", "video/x-flv"},
        {".txt", "text/plain; charset=utf-8"},
    };
    for (const auto &[extension, contentType] : kTypes) {
        const size_t extensionLength = std::strlen(extension);
        if (filePath.size() >= extensionLength &&
            filePath.compare(filePath.size() - extensionLength, extensionLength, extension) == 0) {
            return contentType;
        }
    }
    return "application/octet-stream";
}

bool sendText(TcpSocket &clientSocket, const std::string &text) {
    return clientSocket.sendAll(reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

// 读到空行（\r\n\r\n）为止，只解析第一行 "GET /path?query HTTP/1.1"，其余请求头不看
bool readRequest(TcpSocket &clientSocket, HttpRequest &outputRequest) {
    std::string headerText;
    uint8_t buffer[1024];
    while (headerText.find("\r\n\r\n") == std::string::npos) {
        if (headerText.size() > kMaxRequestHeaderBytes) {
            return false;
        }
        const long receivedBytes = clientSocket.receiveSome(buffer, sizeof(buffer), kRequestHeaderTimeoutMs);
        if (receivedBytes <= 0) {
            return false;
        }
        headerText.append(reinterpret_cast<const char *>(buffer), static_cast<size_t>(receivedBytes));
    }
    const size_t firstSpace = headerText.find(' ');
    const size_t secondSpace = headerText.find(' ', firstSpace + 1);
    if (firstSpace == std::string::npos || secondSpace == std::string::npos) {
        return false;
    }
    outputRequest.method = headerText.substr(0, firstSpace);
    const std::string target = headerText.substr(firstSpace + 1, secondSpace - firstSpace - 1);
    const size_t questionMark = target.find('?');
    outputRequest.path = target.substr(0, questionMark);
    outputRequest.query = questionMark == std::string::npos ? "" : target.substr(questionMark + 1);
    return true;
}

} // namespace

void HttpServer::addRoute(const std::string &pathPrefix, RequestHandler handler) {
    routes.emplace_back(pathPrefix, std::move(handler));
}

bool HttpServer::start(int listenPort) {
    if (!listener.listenOn(listenPort)) {
        return false;
    }
    isRunning = true;
    acceptThread = std::thread(&HttpServer::acceptLoop, this);
    LOGI(kTag, "监听 0.0.0.0:%d", listenPort);
    return true;
}

void HttpServer::stop() {
    if (!isRunning.exchange(false)) {
        return;
    }
    if (acceptThread.joinable()) {
        acceptThread.join();
    }
    listener.close();
    joinFinishedConnections(true);
    LOGI(kTag, "已停止");
}

void HttpServer::acceptLoop() {
    while (isRunning) {
        TcpSocket clientSocket = listener.acceptClient(kAcceptPollTimeoutMs);
        joinFinishedConnections(false);
        if (!clientSocket.isOpen()) {
            continue;
        }
        clientSocket.setSendTimeoutMs(kClientSendTimeoutMs);
        auto connectionPtr = std::make_unique<Connection>();
        Connection *connection = connectionPtr.get();
        ++activeConnectionCount;
        connection->thread = std::thread([this, connection, socket = std::move(clientSocket)]() mutable {
            serveConnection(std::move(socket));
            --activeConnectionCount;
            connection->isFinished = true;
        });
        connections.push_back(std::move(connectionPtr));
    }
}

void HttpServer::joinFinishedConnections(bool shouldJoinAll) {
    for (auto iterator = connections.begin(); iterator != connections.end();) {
        Connection &connection = **iterator;
        if (shouldJoinAll || connection.isFinished) {
            if (connection.thread.joinable()) {
                connection.thread.join();
            }
            iterator = connections.erase(iterator);
        } else {
            ++iterator;
        }
    }
}

const HttpServer::RequestHandler *HttpServer::findHandler(const std::string &path) const {
    const RequestHandler *bestHandler = nullptr;
    size_t bestPrefixLength = 0;
    for (const auto &[pathPrefix, handler] : routes) {
        if (path.compare(0, pathPrefix.size(), pathPrefix) == 0 && pathPrefix.size() >= bestPrefixLength) {
            bestHandler = &handler;
            bestPrefixLength = pathPrefix.size();
        }
    }
    return bestHandler;
}

void HttpServer::serveConnection(TcpSocket clientSocket) {
    HttpRequest request;
    if (!readRequest(clientSocket, request)) {
        sendHttpTextResponse(clientSocket, 400, "text/plain", "bad request\n");
        return;
    }
    LOGD(kTag, "%s %s", request.method.c_str(), request.path.c_str());
    if (request.method != "GET") {
        sendHttpTextResponse(clientSocket, 405, "text/plain", "only GET\n");
        return;
    }
    const RequestHandler *handler = findHandler(request.path);
    if (handler == nullptr) {
        sendHttpTextResponse(clientSocket, 404, "text/plain", "not found\n");
        return;
    }
    (*handler)(request, clientSocket);
}

bool sendHttpResponseHeader(TcpSocket &clientSocket, int statusCode, const char *contentType, bool isChunked,
                            int64_t contentLengthBytes) {
    std::string headerText = "HTTP/1.1 " + std::to_string(statusCode) + " " + getStatusText(statusCode) + "\r\n";
    headerText += std::string("Content-Type: ") + contentType + "\r\n";
    if (isChunked) {
        headerText += "Transfer-Encoding: chunked\r\n"; // 不知道总长度（直播流没有尽头）时用，RFC 9112 第 7.1 节
    } else {
        headerText += "Content-Length: " + std::to_string(contentLengthBytes) + "\r\n";
    }
    headerText += "Cache-Control: no-cache\r\n";        // m3u8 每次都要拿新的
    headerText += "Access-Control-Allow-Origin: *\r\n"; // 页面不是从板子打开的（比如 Mac 本地文件）也能拉流
    headerText += "Connection: close\r\n\r\n";
    return sendText(clientSocket, headerText);
}

bool sendHttpChunk(TcpSocket &clientSocket, const uint8_t *data, size_t sizeBytes) {
    if (sizeBytes == 0) {
        return true; // 长度 0 的 chunk 表示"结束"，不能拿来发空数据
    }
    char sizeLine[32];
    const int sizeLineLength = snprintf(sizeLine, sizeof(sizeLine), "%zx\r\n", sizeBytes);
    // 拼成一次 send：三次小 send 在关了 Nagle 的 socket 上会变成三个 TCP 包
    std::vector<uint8_t> chunkBytes;
    chunkBytes.reserve(static_cast<size_t>(sizeLineLength) + sizeBytes + 2);
    chunkBytes.insert(chunkBytes.end(), sizeLine, sizeLine + sizeLineLength);
    chunkBytes.insert(chunkBytes.end(), data, data + sizeBytes);
    chunkBytes.push_back('\r');
    chunkBytes.push_back('\n');
    return clientSocket.sendAll(chunkBytes.data(), chunkBytes.size());
}

bool sendHttpLastChunk(TcpSocket &clientSocket) { return sendText(clientSocket, "0\r\n\r\n"); }

bool sendHttpTextResponse(TcpSocket &clientSocket, int statusCode, const char *contentType, const std::string &body) {
    return sendHttpResponseHeader(clientSocket, statusCode, contentType, false, static_cast<int64_t>(body.size())) &&
           sendText(clientSocket, body);
}

bool sendHttpFile(TcpSocket &clientSocket, const std::string &filePath) {
    FilePtr filePtr(fopen(filePath.c_str(), "rb"));
    struct stat fileStat {};
    if (!filePtr || fstat(fileno(filePtr.get()), &fileStat) != 0 || !S_ISREG(fileStat.st_mode)) {
        return sendHttpTextResponse(clientSocket, 404, "text/plain", "not found\n");
    }
    if (!sendHttpResponseHeader(clientSocket, 200, getContentTypeByExtension(filePath), false, fileStat.st_size)) {
        return false;
    }
    std::vector<uint8_t> buffer(64 * 1024);
    size_t readBytes = 0;
    while ((readBytes = fread(buffer.data(), 1, buffer.size(), filePtr.get())) > 0) {
        if (!clientSocket.sendAll(buffer.data(), readBytes)) {
            return false;
        }
    }
    return true;
}

HttpServer::RequestHandler makeStaticFileHandler(const std::string &urlPrefix, const std::string &rootDirectory) {
    return [urlPrefix, rootDirectory](const HttpRequest &request, TcpSocket &clientSocket) {
        std::string relativePath = request.path.substr(urlPrefix.size());
        if (relativePath.find("..") != std::string::npos) { // 不许 /../../etc/passwd 这种跑出根目录
            sendHttpTextResponse(clientSocket, 404, "text/plain", "not found\n");
            return;
        }
        if (relativePath.empty() || relativePath.back() == '/') {
            relativePath += "index.html";
        }
        sendHttpFile(clientSocket, rootDirectory + "/" + relativePath);
    };
}
