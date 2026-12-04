// N1 没有代码（N1 跳过），本阶段新写。只有 N7 用到的最小功能：监听、接受连接、收、发
#pragma once

#include <cstddef>
#include <cstdint>

class TcpSocket {
public:
    TcpSocket() = default;
    explicit TcpSocket(int requestedSocketFd) : socketFd(requestedSocketFd) {}
    ~TcpSocket() { close(); }
    TcpSocket(const TcpSocket &) = delete;
    TcpSocket &operator=(const TcpSocket &) = delete;
    TcpSocket(TcpSocket &&other) noexcept : socketFd(other.socketFd) { other.socketFd = -1; }
    TcpSocket &operator=(TcpSocket &&other) noexcept;

    bool isOpen() const { return socketFd >= 0; }
    int getFd() const { return socketFd; }

    // 发完全部字节才返回 true；对方断开或发送超时（setSendTimeoutMs）返回 false
    bool sendAll(const uint8_t *data, size_t sizeBytes);
    // 等最多 timeoutMs 毫秒，收到多少返回多少；0 = 对方关了连接，-1 = 出错或超时
    long receiveSome(uint8_t *buffer, size_t bufferSizeBytes, int timeoutMs);
    bool setSendTimeoutMs(int timeoutMs);
    void close();

private:
    int socketFd = -1;
};

class TcpListener {
public:
    ~TcpListener() { close(); }
    bool listenOn(int port);
    // 等最多 timeoutMs 毫秒；没有新连接返回一个未打开的 TcpSocket（主线程靠超时定期检查要不要退出）
    TcpSocket acceptClient(int timeoutMs);
    void close();

private:
    int listenFd = -1;
};
