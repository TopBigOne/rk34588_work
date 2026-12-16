#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "media/video_codec.h"

/**
 * 把 NAL 打成 RTP 包。一个对象对应一路 RTP 流（一个 SSRC），自己维护序号。
 * NAL ≤ 负载上限：单 NAL 包（RTP 头后面直接放整个 NAL）；
 * NAL > 负载上限：H.264 FU-A（类型 28，RFC 6184 第 5.8 节）/ H.265 FU（类型 49，RFC 7798 第 4.4.3 节）切成多片。
 * 不用 STAP-A / AP（把多个小 NAL 合进一个包）。
 *
 * 接收端怎么区分：看 RTP 负载第一个字节的低 5 位（NAL 类型）
 *   1～23：单 NAL 包，负载就是一个完整 NAL（RFC 6184 第 5.6 节）
 *   24：STAP-A，一个包里装多个小 NAL（本工程不用）
 *   28：FU-A，一个 NAL 的一片，后面紧跟 1 字节 FU header 说明是第几片
 *
 * 两种包的布局：
 *   单 NAL 包：[RTP 头 12][NAL 头 1][NAL 数据 ...]
 *   FU-A 包  ：[RTP 头 12][FU indicator 1][FU header 1][NAL 数据的一片 ...]   （原 NAL 头不发）
 *     FU indicator：F | NRI（照抄原 NAL 头高 3 位）| 类型 28
 *     FU header   ：S（第一片）| E（最后一片）| R=0 | 原 NAL 类型（5 位）
 *
 * H.265（M3）：NAL 头 2 字节，类型在第一个字节的第 1～6 位：(nal[0] >> 1) & 0x3F；49 = FU（RFC 7798 第 4.4.3 节）
 *   单 NAL 包：[RTP 头 12][NAL 头 2][NAL 数据 ...]
 *   FU 包    ：[RTP 头 12][PayloadHdr 2][FU header 1][NAL 数据的一片 ...]   （原 NAL 头 2 字节不发）
 *     PayloadHdr：照抄原 NAL 头 2 字节，只把类型换成 49
 *     FU header ：S（第一片）| E（最后一片）| 原 NAL 类型（6 位，没有 R 位）
 */
class RtpPacketizer {
public:
    /**
     * @brief 记下这一路 RTP 流的参数
     * @param[in] requestedCodec                 编码格式（H.264 / H.265），决定大 NAL 用哪种分片
     * @param[in] requestedPayloadType           PT（96），写进每个包的 RTP 头
     * @param[in] requestedSsrc                  SSRC，一路流一个随机数，写进每个包的 RTP 头
     * @param[in] requestedInitialSequenceNumber 第一个包的序号（随机），之后每个包 +1
     * @param[in] requestedMaxPayloadBytes       RTP 负载上限（1400，加上 RTP 头、TCP/IP 头不超过以太网 MTU 1500）
     * @note 只存值，不分配资源
     */
    RtpPacketizer(VideoCodec requestedCodec, uint8_t requestedPayloadType, uint32_t requestedSsrc,
                  uint16_t requestedInitialSequenceNumber, size_t requestedMaxPayloadBytes);

    /**
     * @brief 一个 NAL → 1 个单 NAL 包或 N 个 FU 包，追加到 outputPackets
     * @param[in]  nal              NAL（不带起始码）
     * @param[in]  nalSizeBytes     NAL 字节数
     * @param[in]  rtpTimestamp     这一帧的 RTP 时间戳
     * @param[in]  isLastNalOfFrame 是不是这一帧最后一个 NAL：是的话最后一个包 M=1
     * @param[out] outputPackets    每个元素是一个完整 RTP 包（12 字节头 + 负载）
     * @return 无
     */
    void packetizeNal(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                      std::vector<std::vector<uint8_t>> &outputPackets);

    /**
     * @brief 下一个包会用的序号
     * @return 序号（16 位，到 65535 后回到 0）
     */
    uint16_t getNextSequenceNumber() const;

    /**
     * @brief 到现在一共打了多少个包（单 NAL 包 + FU 分片），打统计日志用
     * @return 包数
     */
    int64_t getPacketCount() const;

    /**
     * @brief 到现在一共打了多少个 FU 分片包，打统计日志用
     * @return FU 分片包数（是 getPacketCount 的一部分）
     */
    int64_t getFuPacketCount() const;

private:
    /**
     * @brief 写一个包：RTP 头 + prefix（H.264 FU-A 2 字节、H.265 FU 3 字节，单 NAL 包时为空）+ 负载，追加到 outputPackets
     * @note 参数说明见 rtp_packetizer.cpp
     */
    void appendPacket(bool isMarker, uint32_t rtpTimestamp, const uint8_t *prefix, size_t prefixSizeBytes,
                      const uint8_t *payload, size_t payloadSizeBytes,
                      std::vector<std::vector<uint8_t>> &outputPackets);

    /**
     * @brief 一个大 NAL 切成多个 FU-A 包
     * @note 参数说明和例子见 rtp_packetizer.cpp
     */
    void packetizeH264FuA(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                          std::vector<std::vector<uint8_t>> &outputPackets);

    /**
     * @brief 一个大 H.265 NAL 切成多个 FU 包（M3）
     * @note 参数说明和例子见 rtp_packetizer.cpp
     */
    void packetizeH265Fu(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                         std::vector<std::vector<uint8_t>> &outputPackets);

    VideoCodec codec;            // 编码格式，决定大 NAL 用哪种分片
    uint8_t payloadType;         // RTP 头里的 PT（96）
    uint32_t ssrc;               // RTP 头里的 SSRC，整路流不变
    uint16_t nextSequenceNumber; // 下一个包的序号，每打一个包 +1
    size_t maxPayloadBytes;      // RTP 负载（RTP 头后面的部分）最多多少字节
    int64_t packetCount = 0;     // 统计：一共打了多少包
    int64_t fuPacketCount = 0;   // 统计：其中多少个是 FU 分片
};
