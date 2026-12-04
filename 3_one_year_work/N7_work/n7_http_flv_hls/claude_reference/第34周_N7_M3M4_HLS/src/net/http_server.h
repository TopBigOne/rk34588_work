// 极简 HTTP/1.1 服务：只支持 GET，一个连接一个线程，处理完一个请求就关连接（不做 keep-alive）。
// 不知道 FLV、HLS 的存在：只按路径前缀找处理函数，处理函数自己往 socket 写响应
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net/tcp_socket.h"

struct HttpRequest {
    std::string method; // "GET"
    std::string path;   // 不带 ? 后面的查询串，例如 "/live.flv"
    std::string query;  // ? 后面的部分，没有就是空
};

class HttpServer {
public:
    using RequestHandler = std::function<void(const HttpRequest &request, TcpSocket &clientSocket)>;

    ~HttpServer() { stop(); }
    // 最长前缀匹配："/hls/" 比 "/" 优先
    void addRoute(const std::string &pathPrefix, RequestHandler handler);
    bool start(int listenPort); // 起监听线程
    // 关监听、等所有连接线程结束。长连接（/live.flv）的处理函数要先被叫停（队列 abort），否则这里会一直等
    void stop();

    int getActiveConnectionCount() const { return activeConnectionCount.load(); }

private:
    struct Connection {
        std::thread thread;
        std::atomic<bool> isFinished{false};
    };

    void acceptLoop();
    void serveConnection(TcpSocket clientSocket);
    const RequestHandler *findHandler(const std::string &path) const;
    void joinFinishedConnections(bool shouldJoinAll);

    std::vector<std::pair<std::string, RequestHandler>> routes;
    TcpListener listener;
    std::thread acceptThread;
    std::atomic<bool> isRunning{false};
    std::atomic<int> activeConnectionCount{0};
    std::list<std::unique_ptr<Connection>> connections; // 只有 accept 线程和 stop() 碰它（stop 先 join accept 线程）
};

// 响应头。isChunked = true 时忽略 contentLengthBytes，加 Transfer-Encoding: chunked
bool sendHttpResponseHeader(TcpSocket &clientSocket, int statusCode, const char *contentType, bool isChunked,
                            int64_t contentLengthBytes);
// 一个 chunk："<十六进制长度>\r\n<数据>\r\n"
bool sendHttpChunk(TcpSocket &clientSocket, const uint8_t *data, size_t sizeBytes);
// 结束标记："0\r\n\r\n"
bool sendHttpLastChunk(TcpSocket &clientSocket);
bool sendHttpTextResponse(TcpSocket &clientSocket, int statusCode, const char *contentType, const std::string &body);
// 把文件整个发出去（Content-Length）；文件不存在回 404
bool sendHttpFile(TcpSocket &clientSocket, const std::string &filePath);

// 静态文件处理函数：URL urlPrefix + 相对路径 → rootDirectory + 相对路径；以 / 结尾时加 index.html
HttpServer::RequestHandler makeStaticFileHandler(const std::string &urlPrefix, const std::string &rootDirectory);
