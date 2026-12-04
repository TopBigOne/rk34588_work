// WS-Discovery 设备发现：往 239.255.255.250:3702 发 Probe（SOAP over UDP），收各设备单播回来的 ProbeMatch。
// 组播只能在同一个二层网段里走，adb 转发不了（adb forward 只做 TCP）。
// 也支持“定向 Probe”：知道设备 IP 时直接单播发到 IP:3702（板子没网线时在回环上自测用）
#pragma once

#include <string>
#include <vector>

#include "onvif/onvif_xml.h"

class WsDiscoveryClient {
public:
    WsDiscoveryClient() = default;
    ~WsDiscoveryClient();
    WsDiscoveryClient(const WsDiscoveryClient &) = delete;
    WsDiscoveryClient &operator=(const WsDiscoveryClient &) = delete;

    // requestedInterfaceAddress：多网卡时指定从哪块网卡发组播（例 eth0 的 IP），空串 = 系统默认
    bool openSocket(const std::string &requestedInterfaceAddress);
    // targetAddress：空串 = 组播 239.255.255.250；否则单播发到这个 IP
    bool sendProbe(const std::string &targetAddress);
    // 收满 waitMs 才返回（设备回复的时间不一定）。只收 RelatesTo 对得上本次 Probe 的，按 EndpointReference 去重
    std::vector<DiscoveredDevice> receiveProbeMatches(int waitMs);

private:
    int socketFd = -1;
    std::string probeMessageUuid;
};

std::string generateUuid(); // 随机 UUID（v4 格式），Probe 的 MessageID 用
