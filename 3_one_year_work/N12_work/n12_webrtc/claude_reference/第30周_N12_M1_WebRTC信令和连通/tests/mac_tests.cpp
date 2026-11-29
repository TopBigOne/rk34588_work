// Mac 上的单元测试：不依赖 libdatachannel、MPP 的部分。自写 CHECK，不引入 gtest
#include <cstdio>
#include <string>
#include <vector>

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

int main() {
    testSdpJson();
    testSdpLineEndings();
    std::printf("通过 %d 条，失败 %d 条\n", g_passedCount, g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
