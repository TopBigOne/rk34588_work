#include "onvif/ws_discovery_client.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <openssl/rand.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"
#include "common/time_utils.h"

static const char *kTag = "WsDiscovery";
static const char *kMulticastAddress = "239.255.255.250";
static constexpr int kDiscoveryPort = 3702;

std::string generateUuid() {
    unsigned char randomBytes[16];
    RAND_bytes(randomBytes, sizeof(randomBytes));
    randomBytes[6] = static_cast<unsigned char>((randomBytes[6] & 0x0F) | 0x40); // 版本 4（随机）
    randomBytes[8] = static_cast<unsigned char>((randomBytes[8] & 0x3F) | 0x80); // 变体 RFC 4122
    char text[37];
    std::snprintf(text, sizeof(text), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  randomBytes[0], randomBytes[1], randomBytes[2], randomBytes[3], randomBytes[4], randomBytes[5],
                  randomBytes[6], randomBytes[7], randomBytes[8], randomBytes[9], randomBytes[10], randomBytes[11],
                  randomBytes[12], randomBytes[13], randomBytes[14], randomBytes[15]);
    return text;
}

WsDiscoveryClient::~WsDiscoveryClient() {
    if (socketFd >= 0) {
        close(socketFd);
    }
}

bool WsDiscoveryClient::openSocket(const std::string &requestedInterfaceAddress) {
    // 端口用系统随机分配的：设备把 ProbeMatch 单播回“发 Probe 的那个源 IP + 源端口”
    socketFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (socketFd < 0) {
        LOGE(kTag, "socket：%s", strerror(errno));
        return false;
    }
    // TTL 1：组播只在本网段，不过路由器（WS-Discovery 规定的就是本网段发现）
    const unsigned char multicastTtl = 1;
    setsockopt(socketFd, IPPROTO_IP, IP_MULTICAST_TTL, &multicastTtl, sizeof(multicastTtl));
    if (!requestedInterfaceAddress.empty()) {
        in_addr interfaceAddress = {};
        inet_pton(AF_INET, requestedInterfaceAddress.c_str(), &interfaceAddress);
        if (setsockopt(socketFd, IPPROTO_IP, IP_MULTICAST_IF, &interfaceAddress, sizeof(interfaceAddress)) != 0) {
            LOGE(kTag, "IP_MULTICAST_IF %s：%s", requestedInterfaceAddress.c_str(), strerror(errno));
            return false;
        }
    }
    return true;
}

bool WsDiscoveryClient::sendProbe(const std::string &targetAddress) {
    probeMessageUuid = generateUuid();
    const std::string probeText = buildProbeEnvelope(probeMessageUuid);
    sockaddr_in destination = {};
    destination.sin_family = AF_INET;
    destination.sin_port = htons(kDiscoveryPort);
    const std::string destinationIp = targetAddress.empty() ? kMulticastAddress : targetAddress;
    inet_pton(AF_INET, destinationIp.c_str(), &destination.sin_addr);
    if (sendto(socketFd, probeText.data(), probeText.size(), 0, reinterpret_cast<sockaddr *>(&destination),
               sizeof(destination)) < 0) {
        LOGE(kTag, "Probe 发到 %s:%d 失败：%s（没有网卡地址？）", destinationIp.c_str(), kDiscoveryPort, strerror(errno));
        return false;
    }
    LOGI(kTag, "Probe 已发到 %s:%d（%zu 字节，MessageID uuid:%s）", destinationIp.c_str(), kDiscoveryPort,
         probeText.size(), probeMessageUuid.c_str());
    return true;
}

std::vector<DiscoveredDevice> WsDiscoveryClient::receiveProbeMatches(int waitMs) {
    std::vector<DiscoveredDevice> devices;
    const int64_t deadlineUs = getSteadyTimeUs() + int64_t{waitMs} * 1000;
    char receiveBuffer[65536];
    while (true) {
        const int leftMs = static_cast<int>((deadlineUs - getSteadyTimeUs()) / 1000);
        pollfd pollEntry = {socketFd, POLLIN, 0};
        if (leftMs <= 0 || poll(&pollEntry, 1, leftMs) != 1) {
            break;
        }
        sockaddr_in sender = {};
        socklen_t senderLength = sizeof(sender);
        const ssize_t receivedBytes = recvfrom(socketFd, receiveBuffer, sizeof(receiveBuffer), 0,
                                               reinterpret_cast<sockaddr *>(&sender), &senderLength);
        if (receivedBytes <= 0) {
            continue;
        }
        DiscoveredDevice device;
        if (!parseProbeMatch(std::string(receiveBuffer, static_cast<size_t>(receivedBytes)), device)) {
            LOGW(kTag, "收到 %zd 字节，不是 ProbeMatch，忽略", receivedBytes);
            continue;
        }
        if (device.relatesTo.find(probeMessageUuid) == std::string::npos) {
            LOGW(kTag, "ProbeMatch 回的不是这次的 Probe（RelatesTo %s），忽略", device.relatesTo.c_str());
            continue;
        }
        char senderIp[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &sender.sin_addr, senderIp, sizeof(senderIp));
        device.ipAddress = senderIp;
        bool isDuplicate = false;
        for (const DiscoveredDevice &knownDevice : devices) {
            isDuplicate = isDuplicate || knownDevice.endpointAddress == device.endpointAddress;
        }
        if (!isDuplicate) {
            devices.push_back(device);
        }
    }
    return devices;
}
