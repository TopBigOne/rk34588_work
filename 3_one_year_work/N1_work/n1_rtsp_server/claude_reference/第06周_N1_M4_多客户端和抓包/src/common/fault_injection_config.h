#pragma once

/**
 * 故障注入开关（默认全关）。故意把服务端弄坏，看客户端（ffplay、N2 的客户端）出什么现象，练“现象 → 定位 → 根因”。
 * 命令行开关名见 app/command_line.h。放在 common 层：rtsp（SDP、回复）、pipeline（发送）、rtp（打包）都要读。
 */
struct FaultInjectionConfig {
    int dropEveryNthPacket = 0;          // > 0：每 N 个 RTP 包少发 1 个，seq 照样 +1（模拟丢包，N2 第 09 周用）
    int initialSequenceNumber = -1;      // ≥ 0：固定初始 seq，例如 65500 测回绕
    int timestampJumpAtFrameIndex = -1;  // ≥ 0：从这一帧起时间戳突然 +90000（跳 1 秒）
    bool shouldCorruptSdpSps = false;    // SDP 里放一个和码流不一致的 SPS
    bool shouldOmitFuEndBit = false;     // FU 分片的最后一片不置 E 位
    bool shouldCloseAfterHalfResponse = false; // DESCRIBE 的回复只发一半就断开（N2 第 09 周用）
};
