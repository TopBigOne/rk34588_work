// Mac 上跑：./build-mac/n9_mac_tests
// 假平台（tests/fake_gb_platform.h）在本机 UDP 上扮演 WVP；设备在另一个线程里跑真正的 GbDeviceSession
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

#include "common/md5_hex.h"
#include "fake_gb_platform.h"
#include "gb28181/gb_device_session.h"
#include "gb28181/manscdp_xml.h"
#include "sip/sip_digest_auth.h"
#include "sip/sip_message.h"

static int g_failedCount = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            std::printf("  通过：%s\n", #condition);                                                                 \
        } else {                                                                                                       \
            std::printf("  失败：%s（%s:%d）\n", #condition, __FILE__, __LINE__);                                    \
            g_failedCount++;                                                                                           \
        }                                                                                                              \
    } while (0)

static void testMd5() {
    std::printf("[MD5]\n");
    CHECK(computeMd5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(computeMd5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
}

static void testDigest() {
    std::printf("[Digest]\n");
    // RFC 2617 3.5 的例子
    DigestChallenge challenge;
    CHECK(parseDigestChallenge("Digest realm=\"testrealm@host.com\", qop=\"auth,auth-int\", "
                               "nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", "
                               "opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"",
                               challenge));
    CHECK(challenge.realm == "testrealm@host.com");
    CHECK(challenge.qop == "auth,auth-int");
    CHECK(isQopAuthOffered(challenge));
    CHECK(computeDigestResponse(challenge, "GET", "/dir/index.html", "Mufasa", "Circle Of Life", "0a4f113b",
                                "00000001") == "6629fae49393a05397450978507c4ef1");
    // RFC 2069（不带 qop）的同一组输入；期望值用 python hashlib 按公式算的（2026-11-29）
    challenge.qop.clear();
    CHECK(computeDigestResponse(challenge, "GET", "/dir/index.html", "Mufasa", "Circle Of Life", "", "") ==
          "670fd8c2df070c60b045671b8b24ff02");
    CHECK(!parseDigestChallenge("Basic realm=\"x\"", challenge));
    CHECK(!parseDigestChallenge("Digest realm=\"x\", nonce=\"y\", algorithm=SHA-256", challenge));
}

static void testSipMessage() {
    std::printf("[SIP 报文]\n");
    const std::string rawText = "SIP/2.0 401 Unauthorized\r\n"
                                "Via: SIP/2.0/UDP 192.168.1.2:5060;rport=5060;branch=z9hG4bKabc;received=192.168.1.2\r\n"
                                "v: SIP/2.0/UDP 10.0.0.1:5060;branch=z9hG4bKdef\r\n"
                                "From: <sip:34020000001320000001@3402000000>;tag=111\r\n"
                                "To: <sip:34020000001320000001@3402000000>;tag=222\r\n"
                                "i: abc@192.168.1.2\r\n"
                                "CSeq: 1 REGISTER\r\n"
                                "WWW-Authenticate: Digest realm=\"3402000000\",\r\n"
                                " nonce=\"n1\"\r\n"
                                "Content-Length: 4\r\n"
                                "\r\n"
                                "body";
    SipMessage message;
    CHECK(parseSipMessage(rawText, message));
    CHECK(!message.isRequest);
    CHECK(message.statusCode == 401);
    CHECK(message.reasonPhrase == "Unauthorized");
    CHECK(message.getAllHeaders("via").size() == 2);
    CHECK(message.getCallId() == "abc@192.168.1.2");
    CHECK(message.getCSeqNumber() == 1);
    CHECK(message.getCSeqMethod() == "REGISTER");
    CHECK(message.getHeader("www-authenticate") == "Digest realm=\"3402000000\", nonce=\"n1\"");
    CHECK(message.body == "body");
    CHECK(getHeaderParameter(message.getHeader("To"), "tag") == "222");
    CHECK(getSipUriUser(message.getHeader("From")) == "34020000001320000001");

    SipMessage truncatedMessage;
    CHECK(!parseSipMessage(rawText.substr(0, rawText.size() - 2), truncatedMessage)); // Content-Length 比实际多

    SipMessage request;
    request.isRequest = true;
    request.method = "MESSAGE";
    request.requestUri = "sip:34020000002000000001@3402000000";
    request.addHeader("CSeq", "7 MESSAGE");
    request.addHeader("Content-Length", "999"); // 序列化时会被换成真实长度
    request.body = "<x/>";
    const std::string serializedText = serializeSipMessage(request);
    SipMessage parsedBack;
    CHECK(parseSipMessage(serializedText, parsedBack));
    CHECK(parsedBack.isRequest && parsedBack.method == "MESSAGE");
    CHECK(parsedBack.requestUri == request.requestUri);
    CHECK(parsedBack.getHeader("Content-Length") == "4");
    CHECK(parsedBack.body == "<x/>");

    const SipMessage response = buildSipResponse(message, 200, "OK");
    CHECK(response.getAllHeaders("Via").size() == 2);
    CHECK(response.getHeader("CSeq") == "1 REGISTER");

    CHECK(getXmlElementText("<Query><CmdType>Catalog</CmdType><SN>17</SN></Query>", "SN") == "17");
}

static GbDeviceConfig makeTestConfig(int platformPort, const std::string &password) {
    GbDeviceConfig config;
    config.deviceId = "34020000001320000001";
    config.deviceName = "test";
    config.channelId = "34020000001310000001";
    config.channelName = "test-channel";
    config.platformId = "34020000002000000001";
    config.platformDomain = "3402000000";
    config.platformIp = "127.0.0.1";
    config.platformPort = platformPort;
    config.password = password;
    config.localSipPort = 0; // 让系统挑
    config.registerExpiresSeconds = 3600;
    config.keepaliveIntervalSeconds = 1;
    config.maxKeepaliveMissCount = 3;
    config.transactionTimeoutMs = 1000;
    config.registerRetryIntervalSeconds = 1;
    return config;
}

// 设备在后台线程里跑，测试结束时 stop（注销）
class DeviceRunner {
public:
    explicit DeviceRunner(const GbDeviceConfig &config) : session(config) {
        deviceThread = std::thread([this] {
            hasStarted = session.start();
            while (hasStarted && !isStopRequested) {
                session.runOnce(20);
            }
            session.stop();
        });
    }
    void stopAndJoin() {
        isStopRequested = true;
        if (deviceThread.joinable()) {
            deviceThread.join();
        }
    }
    ~DeviceRunner() { stopAndJoin(); }
    GbDeviceSession session; // join 之后才能读

private:
    std::atomic<bool> hasStarted{false};
    std::atomic<bool> isStopRequested{false};
    std::thread deviceThread;
};

static void testRegisterAndKeepalive(bool shouldUseQopAuth) {
    std::printf("[注册 + 心跳 + 心跳丢了重注册 + 注销，qop=%s]\n", shouldUseQopAuth ? "auth" : "无");
    FakeGbPlatform platform;
    platform.shouldUseQopAuth = shouldUseQopAuth;
    CHECK(platform.open(0));
    DeviceRunner runner(makeTestConfig(platform.getLocalPort(), "12345678"));

    CHECK(platform.pumpUntil([&] { return platform.registerOkCount == 1; }, 3000));
    CHECK(platform.challengeSentCount == 1);
    CHECK(platform.authRejectedCount == 0);
    CHECK((platform.lastAuthorizationValue.find("qop=auth") != std::string::npos) == shouldUseQopAuth);
    CHECK(platform.pumpUntil([&] { return platform.keepaliveReceivedCount >= 2; }, 3000));

    // 平台"重启"：不再回心跳 → 设备连续 3 次没回后重新注册
    platform.shouldAnswerKeepalive = false;
    const int64_t silentStartUs = getSteadyTimeUs();
    CHECK(platform.pumpUntil([&] { return platform.registerOkCount == 2; }, 8000));
    const int64_t reRegisterAfterMs = (getSteadyTimeUs() - silentStartUs) / 1000;
    std::printf("  不回心跳后 %lld ms 重新注册上\n", static_cast<long long>(reRegisterAfterMs));
    CHECK(reRegisterAfterMs >= 2000 && reRegisterAfterMs <= 5000);
    platform.shouldAnswerKeepalive = true;
    const int keepaliveCountBefore = platform.keepaliveReceivedCount;
    CHECK(platform.pumpUntil([&] { return platform.keepaliveReceivedCount > keepaliveCountBefore; }, 3000));

    std::thread stopThread([&] { runner.stopAndJoin(); });
    platform.pumpUntil([&] { return platform.unregisterOkCount == 1; }, 4000);
    stopThread.join();
    CHECK(platform.unregisterOkCount == 1);
    CHECK(runner.session.getRegisterSuccessCount() == 2);
    CHECK(runner.session.getKeepaliveOkCount() >= 3);
    CHECK(!runner.session.isAuthFailed());
}

static void testWrongPassword() {
    std::printf("[密码错：鉴权失败后不再重试]\n");
    FakeGbPlatform platform;
    CHECK(platform.open(0));
    DeviceRunner runner(makeTestConfig(platform.getLocalPort(), "wrong-password"));
    platform.pumpUntil([] { return false; }, 3000); // 收 3 秒，看设备会不会一直重发
    runner.stopAndJoin();
    CHECK(runner.session.isAuthFailed());
    CHECK(platform.registerRequestCount == 2); // 不带鉴权 1 次 + 带鉴权 1 次，之后不再发
    CHECK(platform.authRejectedCount == 1);
    CHECK(platform.registerOkCount == 0);
}

static void testPlatformDown() {
    std::printf("[平台没起：REGISTER 超时后按间隔重试，不刷屏]\n");
    SipUdpTransport silentPlatform; // 只收不回
    CHECK(silentPlatform.bindLocalPort(0));
    DeviceRunner runner(makeTestConfig(silentPlatform.getLocalPort(), "12345678"));
    int receivedRegisterCount = 0;
    const int64_t deadlineUs = getSteadyTimeUs() + 4'500'000;
    while (getSteadyTimeUs() < deadlineUs) {
        std::string text;
        std::string senderIp;
        int senderPort = 0;
        SipMessage message;
        if (silentPlatform.receive(20, text, senderIp, senderPort) && parseSipMessage(text, message) &&
            message.method == "REGISTER") {
            ++receivedRegisterCount;
        }
    }
    runner.stopAndJoin();
    // 超时 1 秒 + 重试间隔 1 秒：0、2、4 秒各发一次
    std::printf("  4.5 秒内收到 REGISTER %d 次\n", receivedRegisterCount);
    CHECK(receivedRegisterCount >= 2 && receivedRegisterCount <= 3);
    CHECK(runner.session.getRegisterSuccessCount() == 0);
}

int main() {
    testMd5();
    testDigest();
    testSipMessage();
    testRegisterAndKeepalive(true);
    testRegisterAndKeepalive(false);
    testWrongPassword();
    testPlatformDown();
    std::printf("\n%s：失败 %d 条\n", g_failedCount == 0 ? "全部通过" : "有失败", g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
