#include "rtp/interleaved_frame.h"
/**
 * @brief 给一个 RTP 包加 4 字节 interleaved 头，追加到 output（RFC 2326 第 10.12 节）
 * @param[in]  channel          通道号：SETUP 时 interleaved=0-1 里的 0（RTP）
 * @param[in]  rtpPacket        RTP 包
 * @param[in]  packetSizeBytes  RTP 包字节数（≤ 65535）
 * @param[out] output           追加：'$'(0x24) + 通道号 + 2 字节长度（大端）+ RTP 包
 * @return 无
 * @note RTSP 文本和 RTP 走同一条 TCP 连接，接收端看到 '$' 就知道后面是二进制数据帧，按长度读完，
 *       看到字母就当成 RTSP 文本解析
 */
void appendInterleavedFrame(uint8_t channel, const uint8_t *rtpPacket, size_t packetSizeBytes,
                            std::vector<uint8_t> &output) {
    output.push_back('$');
    output.push_back(channel);
    output.push_back(static_cast<uint8_t>(packetSizeBytes >> 8));
    output.push_back(static_cast<uint8_t>(packetSizeBytes & 0xFF));
    output.insert(output.end(), rtpPacket, rtpPacket + packetSizeBytes);
}
