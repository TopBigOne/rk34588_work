#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <netinet/in.h>

inline constexpr uint8_t kPsPayloadType = 96;       // 和 SDP 里 a=rtpmap:96 PS/90000 对应
inline constexpr size_t kMaxRtpPayloadBytes = 1400; // 12 + 1400 + IP/UDP 头 28 < 以太网 MTU 1500，不分片

class RtpPsSender {
public:
    RtpPsSender() = default;
    ~RtpPsSender();
    RtpPsSender(const RtpPsSender &) = delete;
    RtpPsSender &operator=(const RtpPsSender &) = delete;

    bool open(const std::string &remoteIp, int remotePort, uint32_t requestedSsrc, int requestedLocalPort);
    // 一段 PS 按 ≤ 1400 字节拆包；同一帧的包时间戳相同，最后一个包 M = 1；seq 每包加 1
    bool sendPsFrame(const std::vector<uint8_t> &psBytes, uint32_t rtpTimestamp90kHz);
    void closeSocket();

    // 故障注入：每 N 个包丢 1 个（seq 照样加，接收端看到的就是丢包）；0 = 不丢
    void setDropEveryNthPacket(int requestedDropEveryNthPacket) { dropEveryNthPacket = requestedDropEveryNthPacket; }
    int64_t getSentPacketCount() const { return sentPacketCount; }
    int64_t getDroppedPacketCount() const { return droppedPacketCount; }

private:
    int socketFd = -1;
    sockaddr_in remoteAddress{};
    uint32_t ssrc = 0;
    uint16_t nextSequenceNumber = 0;
    int dropEveryNthPacket = 0;
    int64_t packetIndex = 0;
    int64_t sentPacketCount = 0;
    int64_t droppedPacketCount = 0;
    std::vector<uint8_t> packetBuffer;
};
