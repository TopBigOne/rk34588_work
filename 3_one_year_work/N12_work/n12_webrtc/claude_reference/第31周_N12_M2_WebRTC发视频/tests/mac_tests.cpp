// Mac 上的单元测试：不依赖 libdatachannel、MPP 的部分。自写 CHECK，不引入 gtest
#include <cstdio>
#include <string>
#include <vector>

#include "webrtc/rtcp_feedback_parser.h"
#include "webrtc/sdp_text.h"

static int g_failedCount = 0;
static int g_passedCount = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            ++g_passedCount;                                                                                           \
        } else {                                                                                                       \
            ++g_failedCount;                                                                                           \
            std::printf("  失败：%s（第 %d 行）\n", #condition, __LINE__);                                             \
        }                                                                                                              \
    } while (0)

static void testSdpJson() {
    std::printf("== SDP ↔ JSON\n");
    const std::string sdp = "v=0\r\no=- 1 2 IN IP4 127.0.0.1\r\na=candidate:1 1 UDP 2122317823 192.168.1.5 5000 typ "
                            "host\r\na=fmtp:96 \"quoted\" back\\slash\ttab\r\n";
    const std::string jsonLine = convertDescriptionToJsonLine({"offer", sdp});
    CHECK(jsonLine.find('\n') == std::string::npos); // 一行
    CHECK(jsonLine.find("\\r\\n") != std::string::npos);
    SessionDescriptionText parsed;
    CHECK(parseDescriptionFromJsonLine(jsonLine, parsed));
    CHECK(parsed.type == "offer");
    CHECK(parsed.sdp == sdp);
    CHECK(countSdpCandidateLines(sdp) == 1);

    // 浏览器 JSON.stringify(pc.localDescription)：字段顺序是 type 在前；也可能 sdp 在前、有空格、有 \u 转义
    const std::string browserJson = R"({ "sdp" : "v=0\r\na=x=y\r\n", "type" : "answer" })";
    CHECK(parseDescriptionFromJsonLine(browserJson, parsed));
    CHECK(parsed.type == "answer");
    CHECK(parsed.sdp == "v=0\r\na=x=y\r\n");

    // 值里出现 "type" 字样不能被当成 key
    const std::string trickyJson = R"({"sdp":"v=0\r\na=\"type\":\"offer\"\r\n","type":"answer"})";
    CHECK(parseDescriptionFromJsonLine(trickyJson, parsed));
    CHECK(parsed.type == "answer");

    CHECK(!parseDescriptionFromJsonLine(R"({"type":"answer"})", parsed));              // 缺 sdp
    CHECK(!parseDescriptionFromJsonLine(R"({"type":"answer","sdp":"hello"})", parsed)); // 不是 v=0 开头
    CHECK(!parseDescriptionFromJsonLine(R"({"type":"answer","sdp":"v=0)", parsed));     // 被截断

    std::string fieldValue;
    CHECK(findJsonStringField(R"({"count":3,"name":"m1"})", "name", fieldValue) && fieldValue == "m1");
    CHECK(!findJsonStringField(R"({"count":3})", "count", fieldValue)); // 不是字符串
}

static void testSdpLineEndings() {
    std::printf("== 多行 SDP 统一换行\n");
    const std::vector<std::string> pastedLines = {"v=0\r", "o=- 1 2 IN IP4 0.0.0.0", "", "s=-\n"};
    CHECK(normalizeSdpLineEndings(pastedLines) == "v=0\r\no=- 1 2 IN IP4 0.0.0.0\r\ns=-\r\n");
}

static void testH264Fmtp() {
    std::printf("== H.264 fmtp\n");
    // SPS：67 64 00 28 ...（High，约束标志 0，Level 4.0）
    const std::vector<uint8_t> highSps = {0x67, 0x64, 0x00, 0x28, 0xAC, 0xD9};
    CHECK(buildH264FmtpFromSps(highSps) == "profile-level-id=640028;packetization-mode=1;level-asymmetry-allowed=1");
    const std::vector<uint8_t> baselineSps = {0x67, 0x42, 0xC0, 0x1F};
    CHECK(buildH264FmtpFromSps(baselineSps).rfind("profile-level-id=42c01f;", 0) == 0);
    CHECK(buildH264FmtpFromSps({0x67, 0x64}).empty());
    // 板子 MPP 实测 SPS 开头 67 64 10 28：constraint_set3 = 1，要规范成 640028，Chrome 才认
    CHECK(buildH264FmtpFromSps({0x67, 0x64, 0x10, 0x28}).rfind("profile-level-id=640028;", 0) == 0);
    CHECK(buildH264FmtpFromSps({0x67, 0x64, 0x0C, 0x1F}).rfind("profile-level-id=640c1f;", 0) == 0);
}

static void testRtcpFeedback() {
    std::printf("== RTCP NACK / PLI 计数\n");
    // 复合包：RR（PT 201，长度 1 → 8 字节）+ NACK（PT 205 FMT 1，2 项）+ PLI（PT 206 FMT 1）
    const std::vector<uint8_t> compoundPacket = {
        0x80, 201, 0x00, 0x01, 0x11, 0x22, 0x33, 0x44,                         // RR，没有报告块
        0x81, 205, 0x00, 0x04, 0, 0, 0, 1, 0x4E, 0x31, 0x32, 0x21,             // NACK 头 + 两个 SSRC
        0x00, 0x64, 0x00, 0x05,                                                // PID 100，BLP 0b101 → 100、101、103
        0x00, 0xC8, 0x00, 0x00,                                                // PID 200，BLP 0 → 200
        0x81, 206, 0x00, 0x02, 0, 0, 0, 1, 0x4E, 0x31, 0x32, 0x21,             // PLI
    };
    RtcpFeedbackCounts counts;
    countRtcpFeedback(compoundPacket.data(), compoundPacket.size(), counts);
    CHECK(counts.nackPacketCount == 1);
    CHECK(counts.nackedSequenceCount == 4);
    CHECK(counts.pliCount == 1);

    // FIR（PT 206 FMT 4）也算“要关键帧”；长度字段超出数据时停止，不越界
    const std::vector<uint8_t> firPacket = {0x84, 206, 0x00, 0x04, 0, 0, 0, 1, 0, 0, 0, 0, 0x4E, 0x31, 0x32, 0x21, 1, 0, 0, 0};
    RtcpFeedbackCounts firCounts;
    countRtcpFeedback(firPacket.data(), firPacket.size(), firCounts);
    CHECK(firCounts.pliCount == 1);
    const std::vector<uint8_t> truncatedPacket = {0x81, 205, 0x00, 0x09, 0, 0, 0, 1};
    RtcpFeedbackCounts truncatedCounts;
    countRtcpFeedback(truncatedPacket.data(), truncatedPacket.size(), truncatedCounts);
    CHECK(truncatedCounts.nackPacketCount == 0);
    // RTP 包（PT 96 带 marker = 0xE0）不会被当成 RTCP 反馈
    const std::vector<uint8_t> rtpPacket = {0x80, 0xE0, 0x00, 0x01, 0, 0, 0, 0, 0x4E, 0x31, 0x32, 0x21};
    RtcpFeedbackCounts rtpCounts;
    countRtcpFeedback(rtpPacket.data(), rtpPacket.size(), rtpCounts);
    CHECK(rtpCounts.nackPacketCount == 0 && rtpCounts.pliCount == 0);
}

int main() {
    testH264Fmtp();
    testRtcpFeedback();
    testSdpJson();
    testSdpLineEndings();
    std::printf("通过 %d 条，失败 %d 条\n", g_passedCount, g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
