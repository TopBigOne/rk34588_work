#pragma once

#include <string>

struct GbDeviceConfig {
    std::string deviceId;    // 20 位国标编码
    std::string deviceName;
    std::string channelId;   // 20 位；第 37 周回 Catalog 用
    std::string channelName; // 只用 ASCII，绕开 GB2312 / UTF-8 的问题（计划第 6 节风险 4）
    std::string manufacturer = "Rockchip";
    std::string model = "RK3588";
    std::string firmware = "n9_gb28181";

    std::string platformId;     // 平台的 SIP 服务器 ID
    std::string platformDomain; // SIP 域，也是 Digest 的 realm（推断，以 401 里的 realm 为准）
    std::string platformIp;
    int platformPort = 0;
    std::string password;

    std::string localIp; // 空 = 按到平台的路由自动找
    int localSipPort = 0;

    int registerExpiresSeconds = 3600;
    int keepaliveIntervalSeconds = 60;
    int maxKeepaliveMissCount = 3;
    int transactionTimeoutMs = 5000; // 发出请求多久没回算超时；简化：不做 RFC 3261 的 T1 翻倍重传，超时就整个流程重来
    int registerRetryIntervalSeconds = 10;
    bool shouldLogSipText = false; // 收发的 SIP 报文全文打出来

    // 第 37 周：点播
    int localRtpPort = 0;         // SDP 应答里写的本地 RTP 端口，推流 socket 绑在这
    int pushFps = 30;             // 文件源按帧号算时间戳用
    int ackTimeoutMs = 32000;     // 回了 200 等 ACK 的上限（RFC 3261 Timer H = 64 × T1 = 32 秒）
    int dropEveryNthRtpPacket = 0; // 故障注入：每 N 个 RTP 包丢 1 个，0 = 不丢
};
