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
 */
class RtpPacketizer {
public:
    /**
     * @param[in] requestedCodec                 编码格式（H.264 / H.265）
     * @param[in] requestedPayloadType           PT（96）
     * @param[in] requestedSsrc                  SSRC
     * @param[in] requestedInitialSequenceNumber 第一个包的序号
     * @param[in] requestedMaxPayloadBytes       RTP 负载上限（1400，加上 RTP 头、TCP/IP 头不超过以太网 MTU 1500）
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
     * @brief 故障注入：true = FU 最后一片不置 E 位
     */
    void setShouldOmitFuEndBit(bool requestedShouldOmitFuEndBit);

    /**
     * @brief 下一个包会用的序号
     */
    uint16_t getNextSequenceNumber() const;

    /**
     * @brief 到现在一共打了多少个包 / 其中多少个是 FU 分片
     */
    int64_t getPacketCount() const;
    int64_t getFuPacketCount() const;

private:
    /**
     * @brief 写一个包：RTP 头 + prefix（FU 的 1～2 字节头，单 NAL 包时为空）+ 负载，追加到 outputPackets
     */
    void appendPacket(bool isMarker, uint32_t rtpTimestamp, const uint8_t *prefix, size_t prefixSizeBytes,
                      const uint8_t *payload, size_t payloadSizeBytes,
                      std::vector<std::vector<uint8_t>> &outputPackets);

    void packetizeH264FuA(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                          std::vector<std::vector<uint8_t>> &outputPackets);

    void packetizeH265Fu(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                         std::vector<std::vector<uint8_t>> &outputPackets);

    VideoCodec codec;
    uint8_t payloadType;
    uint32_t ssrc;
    uint16_t nextSequenceNumber;
    size_t maxPayloadBytes;
    int64_t packetCount = 0;
    int64_t fuPacketCount = 0;
    bool shouldOmitFuEndBit = false;
};
