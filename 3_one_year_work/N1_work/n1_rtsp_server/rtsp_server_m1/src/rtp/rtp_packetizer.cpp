#include "rtp/rtp_packetizer.h"

#include <cstring>

#include "rtp/rtp_header.h"

// H.264 FU-A 的 NAL 类型号（RFC 6184 第 5.2 节表 1）
static constexpr uint8_t kH264FuAType = 28;

// 构造函数和 3 个 get 只是存值、取值，已经写好
RtpPacketizer::RtpPacketizer(VideoCodec requestedCodec, uint8_t requestedPayloadType, uint32_t requestedSsrc,
                             uint16_t requestedInitialSequenceNumber, size_t requestedMaxPayloadBytes) :
    codec(requestedCodec), payloadType(requestedPayloadType), ssrc(requestedSsrc),
    nextSequenceNumber(requestedInitialSequenceNumber), maxPayloadBytes(requestedMaxPayloadBytes) {}


/**
 * 拼一个完整的 RTP 包，追加到 outputPackets;
 * 1. 包长 = kRtpHeaderBytes + prefixSizeBytes + payloadSizeBytes
 * 2. writeRtpHeader 写头，用 nextSequenceNumber；再拷 prefix（可能为空）、payload
 * 3. nextSequenceNumber +1（uint16_t 自动回绕），packetCount +1
 * @param isMarker
 * @param rtpTimestamp
 * @param prefix
 * @param prefixSizeBytes
 * @param payload
 * @param payloadSizeBytes
 * @param outputPackets
 */
void RtpPacketizer::appendPacket(bool isMarker, uint32_t rtpTimestamp, const uint8_t *prefix, size_t prefixSizeBytes,
                                 const uint8_t *payload, size_t payloadSizeBytes,
                                 std::vector<std::vector<uint8_t>> &outputPackets) {
    std::vector<uint8_t> packet(kRtpHeaderBytes + prefixSizeBytes + payloadSizeBytes);
    writeRtpHeader(packet.data(), isMarker, payloadType, nextSequenceNumber, rtpTimestamp, ssrc);
    if (prefixSizeBytes > 0) {
        memcpy(packet.data() + kRtpHeaderBytes, prefix, prefixSizeBytes);
    }
    memcpy(packet.data() + kRtpHeaderBytes + prefixSizeBytes, payload, payloadSizeBytes);
    outputPackets.push_back(std::move(packet));
    ++nextSequenceNumber; // uint16_t到65535 再加1，自动绕成0
    ++packetCount;
}

/**
 * @brief 一个 NAL → 1 个单 NAL 包或 N 个 FU 包，追加到 outputPackets
 * NAL ≤ maxPayloadBytes：单 NAL 包，负载就是整个 NAL（含 NAL 头），prefix 为空，M = isLastNalOfFrame
 * NAL >  maxPayloadBytes：H.264 走 packetizeH264FuA；H.265 M3 再加
 * @param[in]  nal              NAL（不带起始码）
 * @param[in]  nalSizeBytes     NAL 字节数
 * @param[in]  rtpTimestamp     这一帧的 RTP 时间戳
 * @param[in]  isLastNalOfFrame 是不是这一帧最后一个 NAL：是的话最后一个包 M=1
 * @param[out] outputPackets    每个元素是一个完整 RTP 包（12 字节头 + 负载）
 * @return 无
 */
void RtpPacketizer::packetizeNal(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp, bool isLastNalOfFrame,
                                 std::vector<std::vector<uint8_t>> &outputPackets) {
    if (nalSizeBytes == 0) {
        return;
    }
    // 单个NAL 包：负载就是整个NAL（包括NAL头），接收端看负载第一个字节的类型1~23，就知道是单NAL包
    if (nalSizeBytes <= maxPayloadBytes) {
        appendPacket(isLastNalOfFrame, rtpTimestamp, nullptr, 0, nal, nalSizeBytes, outputPackets);
        return;
    }
    if (codec == VideoCodec::H264) {
        packetizeH264FuA(nal, nalSizeBytes, rtpTimestamp, isLastNalOfFrame, outputPackets);
    }
}


/**
 * FU-A 分片（RFC 6184 第 5.8 节）
 *  FU indicator = (nal[0] & 0xE0) | 28        ← F、NRI 照抄原 NAL 头，类型换成 28
 *  FU header    = S<<7 | E<<6 | (nal[0] & 0x1F) ← 第一片 S=1，最后一片 E=1，低 5 位是原 NAL 类型
 *  原 NAL 头那 1 个字节不发，从 nal + 1 开始切，每片最多 maxPayloadBytes - 2 字节（留给上面两个字节）
 *  只有“这一帧最后一个 NAL 的最后一片”M=1；每发一片 fuPacketCount +1
 * @param nal
 * @param nalSizeBytes
 * @param rtpTimestamp
 * @param isLastNalOfFrame
 * @param outputPackets
 */
void RtpPacketizer::packetizeH264FuA(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp,
                                     bool isLastNalOfFrame, std::vector<std::vector<uint8_t>> &outputPackets) {
    // FU indicator :F 和NRI（高3位）照抄原NAL 头，类型换成28
    const uint8_t fuIndicator = static_cast<uint8_t>((nal[0] & 0xE0) | kH264FuAType);
    const uint8_t originalNalType = nal[0] & 0x1F;
    // 原NAL头，不发（接收端用FU indicator 高3位+ FU header的类型拼回来）负载从nal+1 开始
    const uint8_t *remainingData = nal + 1;
    size_t remainingBytes = nalSizeBytes - 1;
    const size_t maxFragmentBytes = maxPayloadBytes - 2; // 减去FU indicator + FU header
    bool isFirstFragment = true;
    while (remainingBytes > 0) {
        const size_t fragmentBytes = remainingBytes < maxFragmentBytes ? remainingBytes : maxFragmentBytes;
        const bool isLastFragment = fragmentBytes == remainingBytes;
        // FU header: S (第一片）|E（最后一片）|R=0|原 NAL类型
        const uint8_t fuHeader = static_cast<uint8_t>((isFirstFragment ? 0x80 : 0x00) |
                                                      (isLastFragment ? 0x40 : 0x00) | originalNalType);
        const uint8_t fuPrefix[2] = {fuIndicator, fuHeader};
        appendPacket(isLastNalOfFrame && isLastFragment, rtpTimestamp, fuPrefix, 2, remainingData, fragmentBytes,
                     outputPackets);
        ++fuPacketCount;
        remainingData += fragmentBytes;
        remainingBytes -= fragmentBytes;
        isFirstFragment = false;
    }
}

uint16_t RtpPacketizer::getNextSequenceNumber() const { return nextSequenceNumber; }

int64_t RtpPacketizer::getPacketCount() const { return packetCount; }

int64_t RtpPacketizer::getFuPacketCount() const { return fuPacketCount; }
