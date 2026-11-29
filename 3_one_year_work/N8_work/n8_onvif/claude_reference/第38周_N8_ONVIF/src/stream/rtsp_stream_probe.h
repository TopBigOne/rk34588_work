// 拿到 RTSP 地址以后真的拉一下流：用 FFmpeg libavformat（N2 自写 RTSP 客户端跳过了，按约定用库），
// 读 packetCount 个视频包，确认地址能用、编码和分辨率对得上
#pragma once

#include <string>

struct RtspStreamInfo {
    std::string codecName;
    int width = 0;
    int height = 0;
    int readPacketCount = 0;
    int keyFrameCount = 0;
    double openMs = 0; // 从 avformat_open_input 到拿到流信息用了多久
};

bool probeRtspStream(const std::string &rtspUrl, int packetCount, RtspStreamInfo &streamInfo);
