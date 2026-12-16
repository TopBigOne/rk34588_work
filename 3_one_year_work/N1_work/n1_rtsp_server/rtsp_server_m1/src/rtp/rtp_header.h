#pragma once

#include <cstddef>
#include <cstdint>

// RTP（Real-time Transport Protocol，RFC 3550）：给每个媒体数据包加一个头，带上序号、时间戳、流标识，
// 接收端靠它发现丢包、排序、按时间播放。RTP 本身不管怎么传，可以走 UDP，也可以像本工程这样夹在 RTSP 的 TCP 连接里。
//
// 固定头的位布局（RFC 3550 第 5.1 节的图，每行 32 位 = 4 字节）：
//
//    0                   1                   2                   3
//    0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
//   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//   |V=2|P|X|  CC   |M|     PT      |       sequence number         |   字节 0～3
//   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//   |                           timestamp                           |   字节 4～7
//   +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
//   |           synchronization source (SSRC) identifier            |   字节 8～11
//   +=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+
//
//   V 版本，固定 2；P 末尾有没有填充；X 有没有扩展头；CC 后面跟几个 CSRC（混流时用）——本工程全是 0
//   M 标记位：视频里表示“这是一帧的最后一个包”（RFC 6184 第 5.1 节）
//   PT 负载类型，和 SDP 里 m= 行、a=rtpmap 的 96 对应

// RTP 固定头 12 字节（没有 CSRC、没有扩展头）
constexpr size_t kRtpHeaderBytes = 12;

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
                    uint32_t rtpTimestamp, uint32_t ssrc);
