#include "sip/sip_udp_transport.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"

static const char *const kTag = "SipUdp";

namespace {

constexpr int kMaxDatagramBytes = 65535;

bool fillIpv4Address(const std::string &ip, int port, sockaddr_in &address) {
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));
    return inet_pton(AF_INET, ip.c_str(), &address.sin_addr) == 1;
}

} // namespace

SipUdpTransport::~SipUdpTransport() { closeSocket(); }

bool SipUdpTransport::bindLocalPort(int requestedLocalPort) {
    closeSocket();
    socketFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (socketFd < 0) {
        LOGE(kTag, "socket 失败：%s", std::strerror(errno));
        return false;
    }
    const int reuseAddress = 1;
    setsockopt(socketFd, SOL_SOCKET, SO_REUSEADDR, &reuseAddress, sizeof(reuseAddress));
    sockaddr_in localAddress;
    fillIpv4Address("0.0.0.0", requestedLocalPort, localAddress);
    if (bind(socketFd, reinterpret_cast<sockaddr *>(&localAddress), sizeof(localAddress)) != 0) {
        LOGE(kTag, "bind UDP %d 失败：%s", requestedLocalPort, std::strerror(errno));
        closeSocket();
        return false;
    }
    socklen_t addressLength = sizeof(localAddress);
    getsockname(socketFd, reinterpret_cast<sockaddr *>(&localAddress), &addressLength);
    localPort = ntohs(localAddress.sin_port);
    return true;
}

bool SipUdpTransport::sendTo(const std::string &remoteIp, int remotePort, const std::string &text) {
    sockaddr_in remoteAddress;
    if (socketFd < 0 || !fillIpv4Address(remoteIp, remotePort, remoteAddress)) {
        LOGE(kTag, "发不了：socket 没开或地址不对（%s:%d）", remoteIp.c_str(), remotePort);
        return false;
    }
    const ssize_t sentBytes = sendto(socketFd, text.data(), text.size(), 0,
                                     reinterpret_cast<const sockaddr *>(&remoteAddress), sizeof(remoteAddress));
    if (sentBytes != static_cast<ssize_t>(text.size())) {
        LOGE(kTag, "sendto %s:%d 失败：%s", remoteIp.c_str(), remotePort, std::strerror(errno));
        return false;
    }
    return true;
}

bool SipUdpTransport::receive(int timeoutMs, std::string &receivedText, std::string &senderIp, int &senderPort) {
    if (socketFd < 0) {
        return false;
    }
    pollfd pollEntry{socketFd, POLLIN, 0};
    if (poll(&pollEntry, 1, timeoutMs) <= 0 || (pollEntry.revents & POLLIN) == 0) {
        return false;
    }
    static thread_local char receiveBuffer[kMaxDatagramBytes];
    sockaddr_in senderAddress;
    socklen_t addressLength = sizeof(senderAddress);
    const ssize_t receivedBytes = recvfrom(socketFd, receiveBuffer, sizeof(receiveBuffer), 0,
                                           reinterpret_cast<sockaddr *>(&senderAddress), &addressLength);
    if (receivedBytes <= 0) {
        return false;
    }
    char ipText[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &senderAddress.sin_addr, ipText, sizeof(ipText));
    senderIp = ipText;
    senderPort = ntohs(senderAddress.sin_port);
    receivedText.assign(receiveBuffer, static_cast<size_t>(receivedBytes));
    return true;
}

void SipUdpTransport::closeSocket() {
    if (socketFd >= 0) {
        close(socketFd);
        socketFd = -1;
    }
    localPort = 0;
}

std::string findLocalIpTowards(const std::string &remoteIp, int remotePort) {
    const int probeFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (probeFd < 0) {
        return {};
    }
    sockaddr_in remoteAddress;
    std::string localIp;
    if (fillIpv4Address(remoteIp, remotePort, remoteAddress) &&
        connect(probeFd, reinterpret_cast<sockaddr *>(&remoteAddress), sizeof(remoteAddress)) == 0) {
        sockaddr_in localAddress;
        socklen_t addressLength = sizeof(localAddress);
        if (getsockname(probeFd, reinterpret_cast<sockaddr *>(&localAddress), &addressLength) == 0) {
            char ipText[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &localAddress.sin_addr, ipText, sizeof(ipText));
            localIp = ipText;
        }
    }
    close(probeFd);
    return localIp;
}
