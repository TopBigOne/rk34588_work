// Mac 上跑的单元测试（自写 CHECK，不引入 gtest）。端到端（ffprobe、curl）见 test_on_mac.sh
#include <cstdio>
#include <cstring>
#include <vector>

#include "mux/avc_decoder_config.h"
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

int main() {
    testSplitAnnexB();
    testAvcDecoderConfigurationRecord();
    testFlvBytes();
    testAccessUnitQueueDropsToKeyFrame();
    printf("%d passed, %d failed\n", g_passedCount, g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
