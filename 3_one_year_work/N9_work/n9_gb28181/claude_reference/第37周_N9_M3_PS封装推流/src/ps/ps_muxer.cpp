#include "ps/ps_muxer.h"

#include <algorithm>

#include "common/byte_writer.h"

namespace {

// 按位从高到低写；PS 的几个头里字段长度不是整字节（3 位、15 位、22 位……），按位写比手算移位不容易错
class BitWriter {
public:
    explicit BitWriter(std::vector<uint8_t> &requestedOutputBytes) : outputBytes(requestedOutputBytes) {}

    void writeBits(uint64_t value, int bitCount) {
        for (int bitIndex = bitCount - 1; bitIndex >= 0; --bitIndex) {
            currentByte = static_cast<uint8_t>((currentByte << 1) | ((value >> bitIndex) & 1));
            if (++bitCountInCurrentByte == 8) {
                outputBytes.push_back(currentByte);
                currentByte = 0;
                bitCountInCurrentByte = 0;
            }
        }
    }
    bool isByteAligned() const { return bitCountInCurrentByte == 0; }

private:
    std::vector<uint8_t> &outputBytes;
    uint8_t currentByte = 0;
    int bitCountInCurrentByte = 0;
};

constexpr uint32_t kMuxRate = 25000;  // 单位 50 字节/秒 → 10 Mbps；只是给解码器的缓冲参考，取大一点不会错
constexpr uint32_t kRateBound = 25000; // system header 里的上限，不小于 kMuxRate
constexpr uint32_t kVideoBufferSizeBound = 1024; // P-STD 缓冲上限，scale=1 时单位 1024 字节 → 1 MB

void appendStartCode(std::vector<uint8_t> &psBytes, uint8_t streamId) {
    appendU8(psBytes, 0x00);
    appendU8(psBytes, 0x00);
    appendU8(psBytes, 0x01);
    appendU8(psBytes, streamId);
}

// 33 位时间戳拆成 3 + 15 + 15 位，每段后面一个 marker 位 1（pack header 的 SCR 和 PES 的 PTS 都这样）
void writeSplitTimestamp(BitWriter &bitWriter, uint64_t timestamp90kHz) {
    bitWriter.writeBits((timestamp90kHz >> 30) & 0x07, 3);
    bitWriter.writeBits(1, 1);
    bitWriter.writeBits((timestamp90kHz >> 15) & 0x7FFF, 15);
    bitWriter.writeBits(1, 1);
    bitWriter.writeBits(timestamp90kHz & 0x7FFF, 15);
    bitWriter.writeBits(1, 1);
}

} // namespace

uint32_t computeMpegCrc32(const uint8_t *data, size_t sizeBytes) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t byteIndex = 0; byteIndex < sizeBytes; ++byteIndex) {
        crc ^= static_cast<uint32_t>(data[byteIndex]) << 24;
        for (int bitIndex = 0; bitIndex < 8; ++bitIndex) {
            crc = (crc & 0x80000000) != 0 ? (crc << 1) ^ 0x04C11DB7 : crc << 1;
        }
    }
    return crc;
}

void PsMuxer::muxVideoFrame(const uint8_t *annexBData, size_t sizeBytes, int64_t ptsUs, bool isKeyFrame,
                            std::vector<uint8_t> &psBytes) {
    const uint64_t pts90kHz = convertUsTo90kHz(ptsUs);
    // SCR = 这一包进解码器的时间。没有 B 帧、PTS = DTS，直接用 PTS（GB28181 设备常见做法，推断）
    appendPackHeader(pts90kHz, psBytes);
    if (isKeyFrame) {
        // 解码器可能从任何一个关键帧开始收（平台中途点播），所以每个关键帧前都说明"有哪些流、各是什么编码"
        appendSystemHeader(psBytes);
        appendProgramStreamMap(psBytes);
    }
    size_t offsetBytes = 0;
    bool isFirstPes = true;
    while (offsetBytes < sizeBytes) {
        const size_t chunkBytes = std::min(kMaxPesPayloadBytes, sizeBytes - offsetBytes);
        appendVideoPes(annexBData + offsetBytes, chunkBytes, isFirstPes, pts90kHz, psBytes);
        offsetBytes += chunkBytes;
        isFirstPes = false;
    }
}

void PsMuxer::appendPackHeader(uint64_t scr90kHz, std::vector<uint8_t> &psBytes) const {
    appendStartCode(psBytes, ps_start_code::kPackHeader);
    BitWriter bitWriter(psBytes);
    bitWriter.writeBits(0x1, 2); // '01' = MPEG-2（MPEG-1 是 '0010'）
    writeSplitTimestamp(bitWriter, scr90kHz);
    bitWriter.writeBits(0, 9);   // SCR_extension（27 MHz 的余数），不用
    bitWriter.writeBits(1, 1);   // marker
    bitWriter.writeBits(kMuxRate, 22);
    bitWriter.writeBits(0x3, 2); // 两个 marker
    bitWriter.writeBits(0x1F, 5); // reserved
    bitWriter.writeBits(0, 3);   // pack_stuffing_length = 0
}

void PsMuxer::appendSystemHeader(std::vector<uint8_t> &psBytes) const {
    appendStartCode(psBytes, ps_start_code::kSystemHeader);
    appendU16BigEndian(psBytes, 6 + 3); // header_length：固定 6 字节 + 每路流 3 字节（只有 1 路视频）
    BitWriter bitWriter(psBytes);
    bitWriter.writeBits(1, 1);
    bitWriter.writeBits(kRateBound, 22);
    bitWriter.writeBits(1, 1);
    bitWriter.writeBits(0, 6);    // audio_bound：没有音频
    bitWriter.writeBits(0, 1);    // fixed_flag：码率不固定
    bitWriter.writeBits(0, 1);    // CSPS_flag
    bitWriter.writeBits(0, 1);    // system_audio_lock_flag
    bitWriter.writeBits(0, 1);    // system_video_lock_flag
    bitWriter.writeBits(1, 1);    // marker
    bitWriter.writeBits(1, 5);    // video_bound：1 路视频
    bitWriter.writeBits(0, 1);    // packet_rate_restriction_flag
    bitWriter.writeBits(0x7F, 7); // reserved
    bitWriter.writeBits(ps_start_code::kVideoStream, 8);
    bitWriter.writeBits(0x3, 2);  // '11'
    bitWriter.writeBits(1, 1);    // P-STD_buffer_bound_scale：视频用 1（单位 1024 字节）
    bitWriter.writeBits(kVideoBufferSizeBound, 13);
}

void PsMuxer::appendProgramStreamMap(std::vector<uint8_t> &psBytes) {
    const size_t psmBegin = psBytes.size();
    appendStartCode(psBytes, ps_start_code::kProgramStreamMap);
    constexpr uint16_t kElementaryStreamMapBytes = 4; // 每路流 4 字节：stream_type、stream_id、info_length(2)
    // program_stream_map_length：这个字段后面的字节数 = 2 + 2 + 2 + 流表 + CRC 4
    appendU16BigEndian(psBytes, 2 + 2 + 2 + kElementaryStreamMapBytes + 4);
    BitWriter bitWriter(psBytes);
    bitWriter.writeBits(1, 1);              // current_next_indicator
    bitWriter.writeBits(0x3, 2);            // reserved
    bitWriter.writeBits(psmVersion & 0x1F, 5); // 内容不变，版本号一直是 0
    bitWriter.writeBits(0x7F, 7);           // reserved
    bitWriter.writeBits(1, 1);              // marker
    appendU16BigEndian(psBytes, 0);         // program_stream_info_length：没有描述符
    appendU16BigEndian(psBytes, kElementaryStreamMapBytes);
    appendU8(psBytes, kPsStreamTypeH264);
    appendU8(psBytes, ps_start_code::kVideoStream);
    appendU16BigEndian(psBytes, 0);         // elementary_stream_info_length
    appendU32BigEndian(psBytes, computeMpegCrc32(psBytes.data() + psmBegin, psBytes.size() - psmBegin));
}

void PsMuxer::appendVideoPes(const uint8_t *payload, size_t payloadBytes, bool shouldWritePts, uint64_t pts90kHz,
                             std::vector<uint8_t> &psBytes) const {
    appendStartCode(psBytes, ps_start_code::kVideoStream);
    const uint8_t headerDataBytes = shouldWritePts ? 5 : 0;
    // PES_packet_length：这个字段后面的字节数 = 固定 3 字节 + 可选头 + 负载
    appendU16BigEndian(psBytes, static_cast<uint32_t>(3 + headerDataBytes + payloadBytes));
    // '10'、不加扰、优先级 0、data_alignment（第一个 PES 从一帧开头开始 = 1）、无版权、拷贝
    appendU8(psBytes, shouldWritePts ? 0x84 : 0x80);
    appendU8(psBytes, shouldWritePts ? 0x80 : 0x00); // PTS_DTS_flags = '10'：只有 PTS（PTS = DTS 时可以不写 DTS）
    appendU8(psBytes, headerDataBytes);
    if (shouldWritePts) {
        BitWriter bitWriter(psBytes);
        bitWriter.writeBits(0x2, 4); // '0010' = 只有 PTS
        writeSplitTimestamp(bitWriter, pts90kHz);
    }
    appendBytes(psBytes, payload, payloadBytes);
}
