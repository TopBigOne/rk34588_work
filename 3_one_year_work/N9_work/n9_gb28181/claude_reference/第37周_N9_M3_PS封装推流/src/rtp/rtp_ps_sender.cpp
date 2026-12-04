#include "rtp/rtp_ps_sender.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <random>
#include <sys/socket.h>
#include <unistd.h>

#include "common/log.h"
#include "rtp/rtp_header.h"

static const char *const kTag = "RtpPs";

RtpPsSender::~RtpPsSender() { closeSocket(); }

bool RtpPsSender::open(const std::string &remoteIp, int remotePort, uint32_t requestedSsrc, int requestedLocalPort) {
    closeSocket();
    std::memset(&remoteAddress, 0, sizeof(remoteAddress));
    remoteAddress.sin_family = AF_INET;
    remoteAddress.sin_port = htons(static_cast<uint16_t>(remotePort));
    if (inet_pton(AF_INET, remoteIp.c_str(), &remoteAddress.sin_addr) != 1) {
        LOGE(kTag, "收流地址不对：%s", remoteIp.c_str());
        return false;
    }
    socketFd = socket(AF_INET, SOCK_DGRAM, 0);
    if (socketFd < 0) {
        LOGE(kTag, "socket 失败：%s", std::strerror(errno));
        return false;
    }
    // 绑 SDP 应答里写的本地端口：有的平台按来源端口过滤（推断），绑上和应答一致最稳
    const int reuseAddress = 1;
    setsockopt(socketFd, SOL_SOCKET, SO_REUSEADDR, &reuseAddress, sizeof(reuseAddress));
    sockaddr_in localAddress{};
    localAddress.sin_family = AF_INET;
    localAddress.sin_port = htons(static_cast<uint16_t>(requestedLocalPort));
    localAddress.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(socketFd, reinterpret_cast<sockaddr *>(&localAddress), sizeof(localAddress)) != 0) {
        LOGE(kTag, "bind UDP %d 失败：%s", requestedLocalPort, std::strerror(errno));
        closeSocket();
        return false;
    }
    ssrc = requestedSsrc;
    // seq 起点随机（RFC 3550 5.1 建议）
    nextSequenceNumber = static_cast<uint16_t>(std::random_device{}());
    packetIndex = 0;
    sentPacketCount = 0;
    droppedPacketCount = 0;
    packetBuffer.resize(kRtpHeaderBytes + kMaxRtpPayloadBytes);
    LOGI(kTag, "RTP/PS → %s:%d，SSRC %u，本地端口 %d", remoteIp.c_str(), remotePort, ssrc, requestedLocalPort);
    return true;
}

bool RtpPsSender::sendPsFrame(const std::vector<uint8_t> &psBytes, uint32_t rtpTimestamp90kHz) {
    if (socketFd < 0) {
        return false;
    }
    size_t offsetBytes = 0;
    while (offsetBytes < psBytes.size()) {
        const size_t payloadBytes = std::min(kMaxRtpPayloadBytes, psBytes.size() - offsetBytes);
        const bool isLastPacketOfFrame = offsetBytes + payloadBytes == psBytes.size();
        writeRtpHeader(packetBuffer.data(), kPsPayloadType, isLastPacketOfFrame, nextSequenceNumber++,
                       rtpTimestamp90kHz, ssrc);
        std::memcpy(packetBuffer.data() + kRtpHeaderBytes, psBytes.data() + offsetBytes, payloadBytes);
        offsetBytes += payloadBytes;
        ++packetIndex;
        if (dropEveryNthPacket > 0 && packetIndex % dropEveryNthPacket == 0) {
            ++droppedPacketCount;
            continue;
        }
        const size_t packetBytes = kRtpHeaderBytes + payloadBytes;
        const ssize_t sentBytes = sendto(socketFd, packetBuffer.data(), packetBytes, 0,
                                         reinterpret_cast<const sockaddr *>(&remoteAddress), sizeof(remoteAddress));
        if (sentBytes != static_cast<ssize_t>(packetBytes)) {
            LOGE(kTag, "sendto 失败：%s", std::strerror(errno));
            return false;
        }
        ++sentPacketCount;
    }
    return true;
}

void RtpPsSender::closeSocket() {
    if (socketFd >= 0) {
        close(socketFd);
        socketFd = -1;
    }
}
