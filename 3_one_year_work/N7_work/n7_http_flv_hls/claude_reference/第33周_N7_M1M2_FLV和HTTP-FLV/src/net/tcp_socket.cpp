#include "net/tcp_socket.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"

static const char *const kTag = "TcpSocket";

namespace {

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL; // Linux：对方断开时 send 返回 EPIPE，不发 SIGPIPE
#else
constexpr int kSendFlags = 0; // macOS 没有 MSG_NOSIGNAL，靠 main 里 signal(SIGPIPE, SIG_IGN)
#endif

bool waitUntilReadable(int fd, int timeoutMs) {
    pollfd pollEntry{};
    pollEntry.fd = fd;
    pollEntry.events = POLLIN;
    return poll(&pollEntry, 1, timeoutMs) > 0;
}

} // namespace

TcpSocket &TcpSocket::operator=(TcpSocket &&other) noexcept {
    if (this != &other) {
        close();
        socketFd = other.socketFd;
        other.socketFd = -1;
    }
    return *this;
}

bool TcpSocket::sendAll(const uint8_t *data, size_t sizeBytes) {
    size_t sentBytes = 0;
    while (sentBytes < sizeBytes) {
        const ssize_t ret = ::send(socketFd, data + sentBytes, sizeBytes - sentBytes, kSendFlags);
        if (ret < 0 && errno == EINTR) {
            continue;
        }
        if (ret <= 0) {
            return false; // EPIPE / ECONNRESET（浏览器关了）或 EAGAIN（发送超时：客户端不收）
        }
        sentBytes += static_cast<size_t>(ret);
    }
    return true;
}

long TcpSocket::receiveSome(uint8_t *buffer, size_t bufferSizeBytes, int timeoutMs) {
    if (!waitUntilReadable(socketFd, timeoutMs)) {
        return -1;
    }
    return static_cast<long>(::recv(socketFd, buffer, bufferSizeBytes, 0));
}

bool TcpSocket::setSendTimeoutMs(int timeoutMs) {
    timeval timeout{};
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    return setsockopt(socketFd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0;
}

void TcpSocket::close() {
    if (socketFd >= 0) {
        ::close(socketFd);
        socketFd = -1;
    }
}

bool TcpListener::listenOn(int port) {
    listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd < 0) {
        LOGE(kTag, "socket 失败：%s", strerror(errno));
        return false;
    }
    // 程序退出后端口会在 TIME_WAIT 里留一会儿，不加这个的话马上重启会 bind 失败（Address already in use）
    const int isReuseEnabled = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &isReuseEnabled, sizeof(isReuseEnabled));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY); // 0.0.0.0：adb forward 进来的（127.0.0.1）和局域网来的都收
    address.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(listenFd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 || ::listen(listenFd, 16) != 0) {
        LOGE(kTag, "监听端口 %d 失败：%s", port, strerror(errno));
        close();
        return false;
    }
    return true;
}

TcpSocket TcpListener::acceptClient(int timeoutMs) {
    if (listenFd < 0 || !waitUntilReadable(listenFd, timeoutMs)) {
        return TcpSocket();
    }
    const int clientFd = ::accept(listenFd, nullptr, nullptr);
    if (clientFd < 0) {
        return TcpSocket();
    }
#ifdef SO_NOSIGPIPE
    const int isNoSigPipeEnabled = 1; // macOS：这个 socket 上不发 SIGPIPE
    setsockopt(clientFd, SOL_SOCKET, SO_NOSIGPIPE, &isNoSigPipeEnabled, sizeof(isNoSigPipeEnabled));
#endif
    // 关掉 Nagle：一帧写完马上发，不攒小包（直播的延迟优先）
    const int isNoDelayEnabled = 1;
    setsockopt(clientFd, IPPROTO_TCP, TCP_NODELAY, &isNoDelayEnabled, sizeof(isNoDelayEnabled));
    return TcpSocket(clientFd);
}

void TcpListener::close() {
    if (listenFd >= 0) {
        ::close(listenFd);
        listenFd = -1;
    }
}
