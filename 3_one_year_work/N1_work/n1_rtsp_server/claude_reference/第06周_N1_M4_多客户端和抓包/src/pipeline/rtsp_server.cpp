#include "pipeline/rtsp_server.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"

static const char *const kTag = "RtspServer";

RtspServer::~RtspServer() {
    if (listenSocketFd >= 0) {
        close(listenSocketFd);
    }
}

bool RtspServer::listenOnPort(uint16_t port) {
    // AF_INET = IPv4，SOCK_STREAM = TCP
    listenSocketFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocketFd < 0) {
        LOGE(kTag, "socket 失败：%s", strerror(errno));
        return false;
    }
    // SO_REUSEADDR：程序刚退出时端口还处于 TIME_WAIT，不加这个马上重启会 bind 失败（Address already in use）
    const int isReuseEnabled = 1;
    setsockopt(listenSocketFd, SOL_SOCKET, SO_REUSEADDR, &isReuseEnabled, sizeof(isReuseEnabled));

    sockaddr_in listenAddress{};
    listenAddress.sin_family = AF_INET;
    listenAddress.sin_addr.s_addr = htonl(INADDR_ANY); // 所有网卡（adb 转发进来的连接来自 127.0.0.1）
    listenAddress.sin_port = htons(port);              // 端口要转成网络字节序（大端）
    if (bind(listenSocketFd, reinterpret_cast<sockaddr *>(&listenAddress), sizeof(listenAddress)) < 0) {
        LOGE(kTag, "bind 端口 %u 失败：%s", port, strerror(errno));
        return false;
    }
    // 第 2 个参数：已完成握手、还没 accept 的连接最多排几个
    if (listen(listenSocketFd, 8) < 0) {
        LOGE(kTag, "listen 失败：%s", strerror(errno));
        return false;
    }
    LOGI(kTag, "在端口 %u 上监听", port);
    return true;
}

int RtspServer::acceptClient() {
    sockaddr_in clientAddress{};
    socklen_t clientAddressSizeBytes = sizeof(clientAddress);
    const int clientSocketFd =
        accept(listenSocketFd, reinterpret_cast<sockaddr *>(&clientAddress), &clientAddressSizeBytes);
    if (clientSocketFd < 0) {
        if (errno != EINTR) {
            LOGW(kTag, "accept 失败：%s", strerror(errno));
        }
        return -1;
    }
    char clientIpText[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &clientAddress.sin_addr, clientIpText, sizeof(clientIpText));
    LOGI(kTag, "新连接：%s:%u（fd=%d）", clientIpText, ntohs(clientAddress.sin_port), clientSocketFd);
    return clientSocketFd;
}

int RtspServer::acceptClientWithTimeout(int timeoutMs) {
    // poll：等监听 socket 变“可读”（有已完成握手的连接在排队），最多等 timeoutMs。返回 0 = 超时
    pollfd listenPollFd{};
    listenPollFd.fd = listenSocketFd;
    listenPollFd.events = POLLIN;
    if (poll(&listenPollFd, 1, timeoutMs) <= 0) {
        return -1;
    }
    return acceptClient();
}
