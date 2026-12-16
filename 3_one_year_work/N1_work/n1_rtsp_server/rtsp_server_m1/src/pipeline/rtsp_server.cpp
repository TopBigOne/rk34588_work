#include "pipeline/rtsp_server.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"

static const char *const kTag = "RtspServer";

// 以下几个函数的说明见 rtsp_server.h
RtspServer::~RtspServer() {
    if (listenSocketFd >= 0) {
        close(listenSocketFd);
    }
}

bool RtspServer::listenOnPort(uint16_t port) {
    // 第 1 步 socket(地址族, 类型, 协议)：AF_INET = IPv4，SOCK_STREAM = TCP，0 = 按类型选默认协议（TCP）。
    //   返回一个 fd，失败返回 -1 并设 errno
    listenSocketFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocketFd < 0) {
        LOGE(kTag, "socket 失败：%s", strerror(errno));
        return false;
    }
    // SO_REUSEADDR：程序刚退出时端口还处于 TIME_WAIT，不加这个马上重启会 bind 失败（Address already in use）
    const int isReuseEnabled = 1;
    setsockopt(listenSocketFd, SOL_SOCKET, SO_REUSEADDR, &isReuseEnabled, sizeof(isReuseEnabled));

    // 第 2 步 bind：把 socket 绑到“哪个 IP + 哪个端口”。sockaddr_in 是 IPv4 地址结构，{} 把没写的字段清零
    sockaddr_in listenAddress{};
    listenAddress.sin_family = AF_INET;
    listenAddress.sin_addr.s_addr = htonl(INADDR_ANY); // 所有网卡（adb 转发进来的连接来自 127.0.0.1）
    listenAddress.sin_port = htons(port);              // 端口要转成网络字节序（大端）
    if (bind(listenSocketFd, reinterpret_cast<sockaddr *>(&listenAddress), sizeof(listenAddress)) < 0) {
        LOGE(kTag, "bind 端口 %u 失败：%s", port, strerror(errno));
        return false;
    }
    // 第 3 步 listen：从这里起内核开始替我们和客户端做 TCP 三次握手。
    //   第 2 个参数：已完成握手、还没 accept 的连接最多排几个
    if (listen(listenSocketFd, 8) < 0) {
        LOGE(kTag, "listen 失败：%s", strerror(errno));
        return false;
    }
    LOGI(kTag, "在端口 %u 上监听", port);
    return true;
}

int RtspServer::acceptClient() {
    // accept：从已完成握手的队列里取一个连接，队列空就阻塞等。
    //   后两个参数是输出：内核把客户端的 IP 和端口写进 clientAddress，长度写回 clientAddressSizeBytes
    //   （调用前要填成结构体大小，告诉内核最多能写多少）
    sockaddr_in clientAddress{};
    socklen_t clientAddressSizeBytes = sizeof(clientAddress);
    const int clientSocketFd =
        accept(listenSocketFd, reinterpret_cast<sockaddr *>(&clientAddress), &clientAddressSizeBytes);
    if (clientSocketFd < 0) {
        if (errno != EINTR) { // EINTR = 被信号打断（例如 Ctrl+C），不算错误，不打日志
            LOGW(kTag, "accept 失败：%s", strerror(errno));
        }
        return -1;
    }
    // inet_ntop：二进制 IP → "127.0.0.1" 这样的文本；INET_ADDRSTRLEN = 16，IPv4 文本最长 15 字符 + '\0'。
    // ntohs：端口从网络字节序（大端）转回本机字节序再打印
    char clientIpText[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &clientAddress.sin_addr, clientIpText, sizeof(clientIpText));
    LOGI(kTag, "新连接：%s:%u（fd=%d）", clientIpText, ntohs(clientAddress.sin_port), clientSocketFd);
    return clientSocketFd;
}
