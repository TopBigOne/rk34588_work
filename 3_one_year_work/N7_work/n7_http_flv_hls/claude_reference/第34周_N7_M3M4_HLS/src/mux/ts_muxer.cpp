#include "mux/ts_muxer.h"

#include <algorithm>

#include "common/byte_writer.h"
#include "mux/crc32_mpeg2.h"
#include "source/h264_nal_utils.h"

namespace {

constexpr uint8_t kVideoStreamId = 0xE0; // PES stream_id：第一路视频
constexpr uint16_t kProgramNumber = 1;
constexpr uint16_t kTransportStreamId = 1;

// TS 包头 4 字节：同步字节 | TEI(0) PUSI PRI(0) PID(13 位) | 加扰(00) 自适应字段控制(2 位) 连续计数(4 位)
void appendTsHeader(std::vector<uint8_t> &tsBytes, uint16_t pid, bool isPayloadUnitStart, bool hasAdaptationField,
                    uint8_t continuityCounter) {
    appendU8(tsBytes, kTsSyncByte);
    appendU8(tsBytes, (isPayloadUnitStart ? 0x40 : 0) | ((pid >> 8) & 0x1F));
    appendU8(tsBytes, pid & 0xFF);
    // 01 = 只有负载，11 = 自适应字段 + 负载
    appendU8(tsBytes, (hasAdaptationField ? 0x30 : 0x10) | (continuityCounter & 0x0F));
}

// PTS 33 位，5 字节：'0010' PTS[32..30] 1 | PTS[29..15] 1 | PTS[14..0] 1（每段后面一个标记位 1）
void appendPesTimestamp(std::vector<uint8_t> &bytes, uint8_t prefixBits, int64_t timestamp90kHz) {
    const uint64_t value = static_cast<uint64_t>(timestamp90kHz) & 0x1FFFFFFFFULL;
    appendU8(bytes, static_cast<uint32_t>(prefixBits << 4 | ((value >> 29) & 0x0E) | 1));
    appendU16BigEndian(bytes, static_cast<uint32_t>(((value >> 14) & 0xFFFE) | 1));
    appendU16BigEndian(bytes, static_cast<uint32_t>(((value << 1) & 0xFFFE) | 1));
}

// PCR 6 字节：base 33 位（90 kHz）+ 6 位保留(全 1) + extension 9 位（27 MHz 的余数，这里写 0）
void appendPcr(std::vector<uint8_t> &bytes, int64_t pcrBase90kHz) {
    const uint64_t base = static_cast<uint64_t>(pcrBase90kHz) & 0x1FFFFFFFFULL;
    appendU32BigEndian(bytes, static_cast<uint32_t>(base >> 1));
    appendU8(bytes, static_cast<uint32_t>(((base & 1) << 7) | 0x7E));
    appendU8(bytes, 0);
}

void appendStartCodeAndNal(std::vector<uint8_t> &bytes, const std::vector<uint8_t> &nalBytes) {
    appendU32BigEndian(bytes, 1); // 00 00 00 01
    appendBytes(bytes, nalBytes);
}

} // namespace

uint8_t TsMuxer::takeContinuityCounter(uint16_t pid) {
    uint8_t &counter = pid == kTsPatPid ? patContinuityCounter
                       : pid == kTsPmtPid ? pmtContinuityCounter
                                          : videoContinuityCounter;
    const uint8_t currentCounter = counter;
    counter = (counter + 1) & 0x0F;
    return currentCounter;
}

void TsMuxer::writePsiSection(uint16_t pid, const std::vector<uint8_t> &section, std::vector<uint8_t> &tsBytes) {
    const size_t packetStart = tsBytes.size();
    appendTsHeader(tsBytes, pid, true, false, takeContinuityCounter(pid));
    appendU8(tsBytes, 0); // pointer_field：section 紧跟在后面
    appendBytes(tsBytes, section);
    tsBytes.resize(packetStart + kTsPacketBytes, 0xFF); // 剩下的填 0xFF
}

void TsMuxer::writePatAndPmt(std::vector<uint8_t> &tsBytes) {
    // section 公共部分：table_id | section_syntax_indicator(1) '0' 保留(11) section_length(12 位) | ...
    auto buildSection = [](uint8_t tableId, uint16_t tableIdExtension, const std::vector<uint8_t> &body) {
        std::vector<uint8_t> section;
        appendU8(section, tableId);
        const uint32_t sectionLength = static_cast<uint32_t>(5 + body.size() + 4); // 从这个字段之后到 CRC 结尾
        appendU16BigEndian(section, 0xB000 | sectionLength);
        appendU16BigEndian(section, tableIdExtension);
        appendU8(section, 0xC1); // 保留(11) version_number(00000) current_next_indicator(1)
        appendU8(section, 0);    // section_number
        appendU8(section, 0);    // last_section_number
        appendBytes(section, body);
        appendU32BigEndian(section, computeCrc32Mpeg2(section.data(), section.size()));
        return section;
    };

    // PAT：节目 1 的 PMT 在哪个 PID
    std::vector<uint8_t> patBody;
    appendU16BigEndian(patBody, kProgramNumber);
    appendU16BigEndian(patBody, 0xE000 | kTsPmtPid); // 保留(111) + PID
    writePsiSection(kTsPatPid, buildSection(0x00, kTransportStreamId, patBody), tsBytes);

    // PMT：PCR 在哪个 PID；节目里有哪些流（类型 + PID）
    std::vector<uint8_t> pmtBody;
    appendU16BigEndian(pmtBody, 0xE000 | kTsVideoPid); // PCR_PID
    appendU16BigEndian(pmtBody, 0xF000);               // program_info_length = 0
    appendU8(pmtBody, kTsStreamTypeH264);
    appendU16BigEndian(pmtBody, 0xE000 | kTsVideoPid);
    appendU16BigEndian(pmtBody, 0xF000); // ES_info_length = 0
    writePsiSection(kTsPmtPid, buildSection(0x02, kProgramNumber, pmtBody), tsBytes);
}

void TsMuxer::writeVideoAccessUnit(const AccessUnit &accessUnit, int64_t pts90kHz, bool shouldWritePcr,
                                   std::vector<uint8_t> &tsBytes) {
    // 第 1 步 拼 PES：PES 头 + Annex-B 的一帧（AUD + [SPS PPS] + 原来的 NAL）
    std::vector<uint8_t> pesBytes;
    appendU8(pesBytes, 0);
    appendU8(pesBytes, 0);
    appendU8(pesBytes, 1);
    appendU8(pesBytes, kVideoStreamId);
    appendU16BigEndian(pesBytes, 0); // PES_packet_length = 0：视频允许"不定长"（一帧常常超过 65535 字节）
    appendU8(pesBytes, 0x80);        // '10' + 不加扰、无优先级等
    appendU8(pesBytes, 0x80);        // PTS_DTS_flags = '10'：只有 PTS（没有 B 帧，DTS = PTS 可以不写）
    appendU8(pesBytes, 5);           // PES_header_data_length：后面 PTS 5 字节
    appendPesTimestamp(pesBytes, 0x2, pts90kHz + kTsPtsOffset90kHz);

    appendStartCodeAndNal(pesBytes, {0x09, 0xF0}); // AUD：primary_pic_type = 7（什么类型都可能）
    const bool hasSps = std::any_of(accessUnit.nalUnits.begin(), accessUnit.nalUnits.end(), [](const auto &nalBytes) {
        return getH264NalType(nalBytes.data()) == h264_nal_type::kSps;
    });
    if (accessUnit.isKeyFrame && !hasSps) {
        appendStartCodeAndNal(pesBytes, parameterSets.sps);
        appendStartCodeAndNal(pesBytes, parameterSets.pps);
    }
    for (const std::vector<uint8_t> &nalBytes : accessUnit.nalUnits) {
        appendStartCodeAndNal(pesBytes, nalBytes);
    }

    // 第 2 步 切成 188 字节的包。第一个包 PUSI = 1，可选带 PCR；最后一个包不够时用自适应字段填充
    size_t pesOffset = 0;
    bool isFirstPacket = true;
    while (pesOffset < pesBytes.size()) {
        const size_t remainingBytes = pesBytes.size() - pesOffset;
        std::vector<uint8_t> adaptationField; // 不含 adaptation_field_length 那 1 个字节
        const bool shouldWritePcrHere = isFirstPacket && shouldWritePcr;
        if (shouldWritePcrHere) {
            // flags：random_access_indicator（关键帧，播放器可以从这里开始）| PCR_flag
            appendU8(adaptationField, (accessUnit.isKeyFrame ? 0x40 : 0) | 0x10);
            appendPcr(adaptationField, pts90kHz + kTsPtsOffset90kHz - kTsPcrLeadOfPts90kHz);
        }
        const bool hasAdaptationField = !adaptationField.empty();
        size_t payloadCapacity = kTsPacketBytes - 4 - (hasAdaptationField ? 1 + adaptationField.size() : 0);
        size_t stuffingBytes = 0;
        bool needsAdaptationField = hasAdaptationField;
        if (remainingBytes < payloadCapacity) {
            // 最后一包：差多少就在自适应字段里填多少个 0xFF
            stuffingBytes = payloadCapacity - remainingBytes;
            needsAdaptationField = true;
        }
        const size_t packetStart = tsBytes.size();
        appendTsHeader(tsBytes, kTsVideoPid, isFirstPacket, needsAdaptationField,
                       takeContinuityCounter(kTsVideoPid));
        if (needsAdaptationField) {
            if (!hasAdaptationField) {
                // 原来没有自适应字段：它自己要占 1 字节长度；只差 1 字节时长度写 0 就够了，不需要 flags
                const size_t adaptationFieldLength = stuffingBytes - 1;
                appendU8(tsBytes, static_cast<uint32_t>(adaptationFieldLength));
                if (adaptationFieldLength > 0) {
                    appendU8(tsBytes, 0x00); // flags 全 0
                    tsBytes.resize(tsBytes.size() + adaptationFieldLength - 1, 0xFF);
                }
            } else {
                appendU8(tsBytes, static_cast<uint32_t>(adaptationField.size() + stuffingBytes));
                appendBytes(tsBytes, adaptationField);
                tsBytes.resize(tsBytes.size() + stuffingBytes, 0xFF);
            }
        }
        const size_t payloadBytes = kTsPacketBytes - (tsBytes.size() - packetStart);
        appendBytes(tsBytes, pesBytes.data() + pesOffset, payloadBytes);
        pesOffset += payloadBytes;
        isFirstPacket = false;
    }
}
