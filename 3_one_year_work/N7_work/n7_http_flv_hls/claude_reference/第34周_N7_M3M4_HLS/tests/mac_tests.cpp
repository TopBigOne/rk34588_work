// Mac 上跑的单元测试（自写 CHECK，不引入 gtest）。端到端（ffprobe、curl）见 test_on_mac.sh
#include <cstdio>
#include <cstring>
#include <vector>

#include "mux/avc_decoder_config.h"
#include "mux/crc32_mpeg2.h"
#include "mux/ts_muxer.h"
#include "mux/flv_tag_builder.h"
#include "pipeline/access_unit_queue.h"
#include "source/h264_nal_utils.h"

static int g_failedCount = 0;
static int g_passedCount = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            ++g_passedCount;                                                                                           \
        } else {                                                                                                       \
            ++g_failedCount;                                                                                           \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);                                                \
        }                                                                                                              \
    } while (0)

static uint32_t readU24(const uint8_t *data) { return data[0] << 16 | data[1] << 8 | data[2]; }
static uint32_t readU32(const uint8_t *data) {
    return static_cast<uint32_t>(data[0]) << 24 | data[1] << 16 | data[2] << 8 | data[3];
}

static void testSplitAnnexB() {
    // 4 字节起始码 + 3 字节起始码 + 结尾多余的 0
    const std::vector<uint8_t> stream = {0, 0, 0, 1, 0x67, 0x42, 0xC0, 0x28, 0, 0, 1, 0x68, 0xCE, 0x3C,
                                         0, 0, 0, 1, 0x65, 0x88, 0x84, 0,    0};
    const std::vector<NalUnitView> nalUnits = splitAnnexBNalUnits(stream.data(), stream.size());
    CHECK(nalUnits.size() == 3);
    CHECK(nalUnits[0].sizeBytes == 4 && getH264NalType(nalUnits[0].data) == h264_nal_type::kSps);
    CHECK(nalUnits[1].sizeBytes == 3 && getH264NalType(nalUnits[1].data) == h264_nal_type::kPps);
    CHECK(nalUnits[2].sizeBytes == 3 && getH264NalType(nalUnits[2].data) == h264_nal_type::kIdrSlice);
    CHECK(isFirstSliceOfPicture(nalUnits[2].data, nalUnits[2].sizeBytes));
    const uint8_t secondSlice[] = {0x41, 0x40}; // first_mb_in_slice ≠ 0：最高位是 0
    CHECK(!isFirstSliceOfPicture(secondSlice, sizeof(secondSlice)));
}

static void testAvcDecoderConfigurationRecord() {
    ParameterSets parameterSets;
    parameterSets.sps = {0x67, 0x42, 0xC0, 0x28, 0xDA};
    parameterSets.pps = {0x68, 0xCE, 0x3C, 0x80};
    const std::vector<uint8_t> record = buildAvcDecoderConfigurationRecord(parameterSets);
    const std::vector<uint8_t> expected = {1, 0x42, 0xC0, 0x28, 0xFF, 0xE1, 0, 5, 0x67, 0x42, 0xC0, 0x28, 0xDA,
                                           1, 0,    4,    0x68, 0xCE, 0x3C, 0x80};
    CHECK(record == expected);

    AccessUnit accessUnit;
    accessUnit.nalUnits = {parameterSets.sps, parameterSets.pps, {0x65, 0x88}};
    const std::vector<uint8_t> avccWithoutParameterSets = convertAccessUnitToAvcc(accessUnit, true);
    CHECK((avccWithoutParameterSets == std::vector<uint8_t>{0, 0, 0, 2, 0x65, 0x88}));
    CHECK(convertAccessUnitToAvcc(accessUnit, false).size() == 4 + 5 + 4 + 4 + 4 + 2);
}

static void testFlvBytes() {
    const std::vector<uint8_t> header = buildFlvFileHeader(true, false);
    const std::vector<uint8_t> expectedHeader = {'F', 'L', 'V', 1, 1, 0, 0, 0, 9, 0, 0, 0, 0};
    CHECK(header == expectedHeader);

    const std::vector<uint8_t> tagData = buildAvcFrameTagData(true, {0, 0, 0, 2, 0x65, 0x88}, 0);
    CHECK(tagData.size() == 5 + 6);
    CHECK(tagData[0] == 0x17 && tagData[1] == 1);
    CHECK(buildAvcFrameTagData(false, {}, 0)[0] == 0x27);

    const uint32_t timestampMs = 0x12345678; // 超过 24 位，检查扩展字节
    const std::vector<uint8_t> tag = buildFlvTag(flv_tag_type::kVideo, timestampMs, tagData);
    CHECK(tag.size() == kFlvTagHeaderBytes + tagData.size() + 4);
    CHECK(tag[0] == 0x09);
    CHECK(readU24(&tag[1]) == tagData.size());
    CHECK(readU24(&tag[4]) == 0x345678 && tag[7] == 0x12);
    CHECK(readU24(&tag[8]) == 0);
    CHECK(std::memcmp(&tag[11], tagData.data(), tagData.size()) == 0);
    CHECK(readU32(&tag[tag.size() - 4]) == kFlvTagHeaderBytes + tagData.size());

    // AMF0："onBoardClock" 字符串 + ECMA 数组，以 00 00 09 结尾
    const std::vector<uint8_t> scriptData = buildBoardClockScriptTagData(1795937442123LL, 4000);
    CHECK(scriptData[0] == 0x02 && scriptData[1] == 0 && scriptData[2] == 12);
    CHECK(std::memcmp(&scriptData[3], "onBoardClock", 12) == 0);
    CHECK(scriptData[15] == 0x08);
    const size_t scriptSize = scriptData.size();
    CHECK(scriptData[scriptSize - 3] == 0 && scriptData[scriptSize - 2] == 0 && scriptData[scriptSize - 1] == 9);
}

static SharedTimedAccessUnit makeUnit(bool isKeyFrame, int64_t ptsUs) {
    auto timedUnitPtr = std::make_shared<TimedAccessUnit>();
    timedUnitPtr->accessUnit.isKeyFrame = isKeyFrame;
    timedUnitPtr->ptsUs = ptsUs;
    return timedUnitPtr;
}

static void testAccessUnitQueueDropsToKeyFrame() {
    AccessUnitQueue queue(3);
    queue.push(makeUnit(true, 0));
    queue.push(makeUnit(false, 1));
    queue.push(makeUnit(false, 2));
    queue.push(makeUnit(false, 3)); // 满了：清空 3 帧，这一帧不是关键帧也丢
    queue.push(makeUnit(false, 4)); // 还在等关键帧：丢
    queue.push(makeUnit(true, 5));  // 关键帧：从这里重新开始
    queue.push(makeUnit(false, 6));
    CHECK(queue.getDroppedCount() == 5);
    SharedTimedAccessUnit poppedUnitPtr;
    CHECK(queue.pop(poppedUnitPtr, 0) == QueuePopResult::Ok && poppedUnitPtr->ptsUs == 5);
    CHECK(queue.pop(poppedUnitPtr, 0) == QueuePopResult::Ok && poppedUnitPtr->ptsUs == 6);
    CHECK(queue.pop(poppedUnitPtr, 10) == QueuePopResult::Timeout);
    queue.abort();
    CHECK(queue.pop(poppedUnitPtr, 1000) == QueuePopResult::Aborted);
}

static void testCrc32Mpeg2() {
    const char *checkText = "123456789"; // CRC-32/MPEG-2 的标准校验值是 0x0376E6E7
    CHECK(computeCrc32Mpeg2(reinterpret_cast<const uint8_t *>(checkText), 9) == 0x0376E6E7);
}

struct ParsedTsPacket {
    uint16_t pid = 0;
    bool isPayloadUnitStart = false;
    uint8_t continuityCounter = 0;
    bool hasPcr = false;
    bool isRandomAccess = false;
    int64_t pcrBase = 0;
    std::vector<uint8_t> payload;
};

static std::vector<ParsedTsPacket> parseTsPackets(const std::vector<uint8_t> &tsBytes, bool &isWellFormed) {
    std::vector<ParsedTsPacket> packets;
    isWellFormed = tsBytes.size() % kTsPacketBytes == 0;
    for (size_t offset = 0; offset + kTsPacketBytes <= tsBytes.size(); offset += kTsPacketBytes) {
        const uint8_t *packet = &tsBytes[offset];
        ParsedTsPacket parsed;
        isWellFormed = isWellFormed && packet[0] == kTsSyncByte;
        parsed.isPayloadUnitStart = (packet[1] & 0x40) != 0;
        parsed.pid = static_cast<uint16_t>((packet[1] & 0x1F) << 8 | packet[2]);
        parsed.continuityCounter = packet[3] & 0x0F;
        const int adaptationControl = (packet[3] >> 4) & 0x3;
        size_t payloadStart = 4;
        if (adaptationControl == 3) {
            const size_t adaptationLength = packet[4];
            if (adaptationLength > 0) {
                parsed.isRandomAccess = (packet[5] & 0x40) != 0;
                parsed.hasPcr = (packet[5] & 0x10) != 0;
                if (parsed.hasPcr) {
                    parsed.pcrBase = static_cast<int64_t>(readU32(&packet[6])) << 1 | (packet[10] >> 7);
                }
            }
            payloadStart = 5 + adaptationLength;
        }
        isWellFormed = isWellFormed && payloadStart <= kTsPacketBytes;
        parsed.payload.assign(packet + payloadStart, packet + kTsPacketBytes);
        packets.push_back(parsed);
    }
    return packets;
}

static int64_t readPesTimestamp(const uint8_t *data) {
    return static_cast<int64_t>((data[0] >> 1) & 0x07) << 30 | static_cast<int64_t>(data[1]) << 22 |
           static_cast<int64_t>(data[2] >> 1) << 15 | static_cast<int64_t>(data[3]) << 7 | (data[4] >> 1);
}

static void testTsPatAndPmt() {
    ParameterSets parameterSets;
    parameterSets.sps = {0x67, 0x42, 0xC0, 0x28};
    parameterSets.pps = {0x68, 0xCE};
    TsMuxer muxer(parameterSets);
    std::vector<uint8_t> tsBytes;
    muxer.writePatAndPmt(tsBytes);
    bool isWellFormed = false;
    const std::vector<ParsedTsPacket> packets = parseTsPackets(tsBytes, isWellFormed);
    CHECK(isWellFormed && packets.size() == 2);
    CHECK(packets[0].pid == kTsPatPid && packets[0].isPayloadUnitStart);
    CHECK(packets[1].pid == kTsPmtPid && packets[1].isPayloadUnitStart);
    for (const ParsedTsPacket &packet : packets) {
        const uint8_t *section = &packet.payload[1]; // 跳过 pointer_field
        const size_t sectionLength = (section[1] & 0x0F) << 8 | section[2];
        CHECK(computeCrc32Mpeg2(section, 3 + sectionLength) == 0); // 连 CRC 一起算，结果为 0
    }
    // PAT：节目 1 → PMT PID
    CHECK(packets[0].payload[1] == 0x00);
    CHECK(((packets[0].payload[11] & 0x1F) << 8 | packets[0].payload[12]) == kTsPmtPid);
    // PMT：PCR_PID、stream_type、视频 PID
    const uint8_t *pmt = &packets[1].payload[1];
    CHECK(pmt[0] == 0x02);
    CHECK(((pmt[8] & 0x1F) << 8 | pmt[9]) == kTsVideoPid);
    CHECK(pmt[12] == kTsStreamTypeH264);
    CHECK(((pmt[13] & 0x1F) << 8 | pmt[14]) == kTsVideoPid);
}

static void checkVideoAccessUnit(size_t sliceSizeBytes, bool isKeyFrame, bool shouldWritePcr) {
    ParameterSets parameterSets;
    parameterSets.sps = {0x67, 0x42, 0xC0, 0x28};
    parameterSets.pps = {0x68, 0xCE};
    TsMuxer muxer(parameterSets);
    AccessUnit accessUnit;
    accessUnit.isKeyFrame = isKeyFrame;
    std::vector<uint8_t> slice(sliceSizeBytes, 0xAB);
    slice[0] = isKeyFrame ? 0x65 : 0x41;
    accessUnit.nalUnits = {slice};
    const int64_t pts90kHz = 90000 * 5 + 3000;
    std::vector<uint8_t> tsBytes;
    muxer.writeVideoAccessUnit(accessUnit, pts90kHz, shouldWritePcr, tsBytes);
    bool isWellFormed = false;
    const std::vector<ParsedTsPacket> packets = parseTsPackets(tsBytes, isWellFormed);
    CHECK(isWellFormed && !packets.empty());
    std::vector<uint8_t> pesBytes;
    for (size_t packetIndex = 0; packetIndex < packets.size(); ++packetIndex) {
        CHECK(packets[packetIndex].pid == kTsVideoPid);
        CHECK(packets[packetIndex].isPayloadUnitStart == (packetIndex == 0));
        CHECK(packets[packetIndex].continuityCounter == (packetIndex & 0x0F));
        pesBytes.insert(pesBytes.end(), packets[packetIndex].payload.begin(), packets[packetIndex].payload.end());
    }
    CHECK(packets[0].hasPcr == shouldWritePcr);
    if (shouldWritePcr) {
        CHECK(packets[0].pcrBase == pts90kHz + kTsPtsOffset90kHz - kTsPcrLeadOfPts90kHz);
        CHECK(packets[0].isRandomAccess == isKeyFrame);
    }
    CHECK(pesBytes[0] == 0 && pesBytes[1] == 0 && pesBytes[2] == 1 && pesBytes[3] == 0xE0);
    CHECK(pesBytes[7] == 0x80 && pesBytes[8] == 5);
    CHECK(readPesTimestamp(&pesBytes[9]) == pts90kHz + kTsPtsOffset90kHz);
    // ES：AUD + (关键帧补的 SPS PPS) + slice，拼起来的长度要正好对上（说明填充没有混进负载）
    const size_t expectedEsBytes = 6 + (isKeyFrame ? 4 + 4 + 4 + 2 : 0) + 4 + sliceSizeBytes;
    CHECK(pesBytes.size() == 14 + expectedEsBytes);
    CHECK(pesBytes[14 + 4] == 0x09);
    CHECK(pesBytes.back() == 0xAB);
}

static void testTsVideoPackets() {
    // 不同大小覆盖：1 个包装得下、正好差 1 字节填充（自适应字段长度写 0）、跨很多包
    const size_t sliceSizes[] = {10, 100, 184 - 14 - 6 - 4 - 1, 5000, 200000};
    for (size_t sliceSizeBytes : sliceSizes) {
        checkVideoAccessUnit(sliceSizeBytes, false, false);
        checkVideoAccessUnit(sliceSizeBytes, false, true);
        checkVideoAccessUnit(sliceSizeBytes, true, true);
    }
}

int main() {
    testSplitAnnexB();
    testAvcDecoderConfigurationRecord();
    testFlvBytes();
    testAccessUnitQueueDropsToKeyFrame();
    testCrc32Mpeg2();
    testTsPatAndPmt();
    testTsVideoPackets();
    printf("%d passed, %d failed\n", g_passedCount, g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
