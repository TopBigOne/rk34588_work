#include "rtp/rtp_header.h"

// 占位阶段函数体为空，编译会报 unused parameter 警告，敲完就没了
/**
 * @brief 写 12 字节 RTP 固定头（RFC 3550 第 5.1 节）
 * @param[out] headerBytes12  至少 12 字节的缓冲区
 * @param[in]  isMarker       M 位：一帧的最后一个包置 1，告诉接收端“这一帧收全了”
 * @param[in]  payloadType    PT，7 位（96）
 * @param[in]  sequenceNumber 序号，每发一个包 +1，16 位回绕。接收端靠它发现丢包、排序
 * @param[in]  rtpTimestamp   时间戳，视频 90 kHz；同一帧的所有包相同
 * @param[in]  ssrc           同步源标识，一路流一个随机数
 * @return 无
 * @note 所有多字节字段都是网络字节序（大端）
 *       字节 0：V(2 位)=2 | P(1)=0 | X(1)=0 | CC(4)=0  → 0x80
 *       字节 1：M(1) | PT(7)
 *       字节 2～3 seq，4～7 timestamp，8～11 SSRC
 */
void writeRtpHeader(uint8_t *headerBytes12, bool isMarker, uint8_t payloadType, uint16_t sequenceNumber,
                    uint32_t rtpTimestamp, uint32_t ssrc) {
    headerBytes12[0] = 0x80;
    headerBytes12[1] = static_cast<uint8_t>((isMarker ? 0x80 : 0x00) | (payloadType & 0x7F));
    headerBytes12[2] = static_cast<uint8_t>(sequenceNumber >> 8);
    headerBytes12[3] = static_cast<uint8_t>(sequenceNumber & 0xFF);
    headerBytes12[4] = static_cast<uint8_t>(rtpTimestamp >> 24);
    headerBytes12[5] = static_cast<uint8_t>(rtpTimestamp >> 16);
    headerBytes12[6] = static_cast<uint8_t>(rtpTimestamp >> 8);
    headerBytes12[7] = static_cast<uint8_t>(rtpTimestamp & 0xFF);
    headerBytes12[8] = static_cast<uint8_t>(ssrc >> 24);
    headerBytes12[9] = static_cast<uint8_t>(ssrc >> 16);
    headerBytes12[10] = static_cast<uint8_t>(ssrc >> 8);
    headerBytes12[11] = static_cast<uint8_t>(ssrc & 0xFF);
}
