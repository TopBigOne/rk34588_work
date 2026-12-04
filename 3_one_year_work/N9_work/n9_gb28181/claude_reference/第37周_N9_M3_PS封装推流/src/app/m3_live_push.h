#pragma once

#include <string>

#include "gb28181/gb_device_config.h"

// M3c：注册 + 心跳 + 回目录；平台点播时把 inputPath 按 30 fps 循环推成 RTP/PS。Ctrl+C 退出
int runM3LivePush(const GbDeviceConfig &config, const std::string &inputPath);

// 不走 SIP，直接把文件推成 RTP/PS 到 receiverIp:receiverPort，推 durationSeconds 秒；用来单独看网口和抓包。
// 注意：ffplay / ffmpeg 4.4 收 RTP 的 MP2P 认不出编码（2026-11-29 实测 Video: none），要在 ZLM 上看或抓包看
int runM3DirectRtpPush(const std::string &receiverIp, int receiverPort, const std::string &inputPath,
                       int durationSeconds);
