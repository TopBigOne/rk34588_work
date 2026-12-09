#include "rtp/rtp_packetizer.h"

#include <cstring>

#include "rtp/rtp_header.h"

// H.264 FU-A 的 NAL 类型号（RFC 6184 第 5.2 节表 1）
static constexpr uint8_t kH264FuAType = 28;
// H.265 FU 的 NAL 类型号（RFC 7798 第 4.4.3 节）
static constexpr uint8_t kH265FuType = 49;

RtpPacketizer::RtpPacketizer(VideoCodec requestedCodec, uint8_t requestedPayloadType, uint32_t requestedSsrc,
                             uint16_t requestedInitialSequenceNumber, size_t requestedMaxPayloadBytes)
    : codec(requestedCodec), payloadType(requestedPayloadType), ssrc(requestedSsrc),
      nextSequenceNumber(requestedInitialSequenceNumber), maxPayloadBytes(requestedMaxPayloadBytes) {}

void RtpPacketizer::packetizeNal(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp,
                                 bool isLastNalOfFrame, std::vector<std::vector<uint8_t>> &outputPackets) {
    if (nalSizeBytes == 0) {
        return;
    }
    // 单 NAL 包：负载就是整个 NAL（包括 NAL 头），接收端看负载第一个字节的类型 1～23 就知道是单 NAL 包
    if (nalSizeBytes <= maxPayloadBytes) {
        appendPacket(isLastNalOfFrame, rtpTimestamp, nullptr, 0, nal, nalSizeBytes, outputPackets);
        return;
    }
    if (codec == VideoCodec::H264) {
        packetizeH264FuA(nal, nalSizeBytes, rtpTimestamp, isLastNalOfFrame, outputPackets);
    } else {
        packetizeH265Fu(nal, nalSizeBytes, rtpTimestamp, isLastNalOfFrame, outputPackets);
    }
}

void RtpPacketizer::packetizeH265Fu(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp,
                                    bool isLastNalOfFrame, std::vector<std::vector<uint8_t>> &outputPackets) {
    // H.265 的 NAL 头有 2 字节：F(1) | Type(6) | LayerId(6) | TID(3)
    // PayloadHdr：照抄原 NAL 头，只把 Type 换成 49。0x81 = 保留 F 位和 LayerId 的最高位
    const uint8_t payloadHeader0 = static_cast<uint8_t>((nal[0] & 0x81) | (kH265FuType << 1));
    const uint8_t payloadHeader1 = nal[1];
    const uint8_t originalNalType = (nal[0] >> 1) & 0x3F;
    // 原 NAL 头（2 字节）不发，负载从 nal + 2 开始
    const uint8_t *remainingData = nal + 2;
    size_t remainingBytes = nalSizeBytes - 2;
    const size_t maxFragmentBytes = maxPayloadBytes - 3; // 减去 PayloadHdr 2 字节 + FU header 1 字节
    bool isFirstFragment = true;
    while (remainingBytes > 0) {
        const size_t fragmentBytes = remainingBytes < maxFragmentBytes ? remainingBytes : maxFragmentBytes;
        const bool isLastFragment = fragmentBytes == remainingBytes;
        // FU header：S | E | 原 NAL 类型（6 位）。和 H.264 的区别：没有 R 位，类型占 6 位
        const uint8_t fuHeader = static_cast<uint8_t>((isFirstFragment ? 0x80 : 0x00) |
                                                      (isLastFragment && !shouldOmitFuEndBit ? 0x40 : 0x00) | originalNalType);
        const uint8_t fuPrefix[3] = {payloadHeader0, payloadHeader1, fuHeader};
        appendPacket(isLastNalOfFrame && isLastFragment, rtpTimestamp, fuPrefix, 3, remainingData, fragmentBytes,
                     outputPackets);
        ++fuPacketCount;
        remainingData += fragmentBytes;
        remainingBytes -= fragmentBytes;
        isFirstFragment = false;
    }
}

void RtpPacketizer::packetizeH264FuA(const uint8_t *nal, size_t nalSizeBytes, uint32_t rtpTimestamp,
                                     bool isLastNalOfFrame, std::vector<std::vector<uint8_t>> &outputPackets) {
    // FU indicator：F 和 NRI（高 3 位）照抄原 NAL 头，类型换成 28
    const uint8_t fuIndicator = static_cast<uint8_t>((nal[0] & 0xE0) | kH264FuAType);
    const uint8_t originalNalType = nal[0] & 0x1F;
    // 原 NAL 头不发（接收端用 FU indicator 的高 3 位 + FU header 的类型拼回来），负载从 nal + 1 开始
    const uint8_t *remainingData = nal + 1;
    size_t remainingBytes = nalSizeBytes - 1;
    const size_t maxFragmentBytes = maxPayloadBytes - 2; // 减去 FU indicator + FU header
    bool isFirstFragment = true;
    while (remainingBytes > 0) {
        const size_t fragmentBytes = remainingBytes < maxFragmentBytes ? remainingBytes : maxFragmentBytes;
        const bool isLastFragment = fragmentBytes == remainingBytes;
        // FU header：S（第一片）| E（最后一片）| R=0 | 原 NAL 类型
        const uint8_t fuHeader = static_cast<uint8_t>((isFirstFragment ? 0x80 : 0x00) |
                                                      (isLastFragment && !shouldOmitFuEndBit ? 0x40 : 0x00) | originalNalType);
        const uint8_t fuPrefix[2] = {fuIndicator, fuHeader};
        appendPacket(isLastNalOfFrame && isLastFragment, rtpTimestamp, fuPrefix, 2, remainingData, fragmentBytes,
                     outputPackets);
        ++fuPacketCount;
        remainingData += fragmentBytes;
        remainingBytes -= fragmentBytes;
        isFirstFragment = false;
    }
}

void RtpPacketizer::appendPacket(bool isMarker, uint32_t rtpTimestamp, const uint8_t *prefix,
                                 size_t prefixSizeBytes, const uint8_t *payload, size_t payloadSizeBytes,
                                 std::vector<std::vector<uint8_t>> &outputPackets) {
    std::vector<uint8_t> packet(kRtpHeaderBytes + prefixSizeBytes + payloadSizeBytes);
    writeRtpHeader(packet.data(), isMarker, payloadType, nextSequenceNumber, rtpTimestamp, ssrc);
    if (prefixSizeBytes > 0) {
        memcpy(packet.data() + kRtpHeaderBytes, prefix, prefixSizeBytes);
    }
    memcpy(packet.data() + kRtpHeaderBytes + prefixSizeBytes, payload, payloadSizeBytes);
    outputPackets.push_back(std::move(packet));
    ++nextSequenceNumber; // uint16_t 到 65535 再加 1 自动回绕成 0
    ++packetCount;
}

void RtpPacketizer::setShouldOmitFuEndBit(bool requestedShouldOmitFuEndBit) {
    shouldOmitFuEndBit = requestedShouldOmitFuEndBit;
}

uint16_t RtpPacketizer::getNextSequenceNumber() const {
    return nextSequenceNumber;
}

int64_t RtpPacketizer::getPacketCount() const {
    return packetCount;
}

int64_t RtpPacketizer::getFuPacketCount() const {
    return fuPacketCount;
}
