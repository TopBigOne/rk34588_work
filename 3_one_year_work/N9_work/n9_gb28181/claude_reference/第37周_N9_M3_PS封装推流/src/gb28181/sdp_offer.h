#pragma once

#include <cstdint>
#include <string>

#include "gb28181/gb_device_config.h"

struct SdpOffer {                  // 平台 INVITE 里的 SDP
    std::string sessionName;       // s=：Play = 实时；Playback / Download = 录像（本阶段只做 Play）
    std::string mediaReceiverIp;   // c=IN IP4 后面的地址：ZLM 收流 IP
    int mediaReceiverPort = 0;     // m=video 后面的端口
    bool isTcpRequested = false;   // m= 里是 TCP/RTP/AVP，或带 a=setup
    std::string ssrcDecimal;       // y=：10 位十进制，第 1 位 0 = 实时、1 = 历史（推断，对照标准附录）
};

bool parseSdpOffer(const std::string &sdpText, SdpOffer &offer);

// 10 位十进制 → uint32；空或不是数字返回 false
bool parseSsrcDecimal(const std::string &ssrcDecimal, uint32_t &ssrc);

std::string buildSdpAnswer(const GbDeviceConfig &config, const std::string &localIp, int localRtpPort,
                           const std::string &ssrcDecimal);
