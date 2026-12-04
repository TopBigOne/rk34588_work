#pragma once

#include <string>

class SipUdpTransport {
public:
    SipUdpTransport() = default;
    ~SipUdpTransport();
    SipUdpTransport(const SipUdpTransport &) = delete;
    SipUdpTransport &operator=(const SipUdpTransport &) = delete;

    bool bindLocalPort(int requestedLocalPort); // 绑 0.0.0.0:端口；0 = 让系统挑
    bool sendTo(const std::string &remoteIp, int remotePort, const std::string &text);
    // 等最多 timeoutMs；超时或出错返回 false
    bool receive(int timeoutMs, std::string &receivedText, std::string &senderIp, int &senderPort);
    int getLocalPort() const { return localPort; }
    void closeSocket();

private:
    int socketFd = -1;
    int localPort = 0;
};

// 到 remoteIp 走哪个网口、本机 IP 是多少：UDP connect 只查路由不发包，再 getsockname。失败返回空串
std::string findLocalIpTowards(const std::string &remoteIp, int remotePort);
