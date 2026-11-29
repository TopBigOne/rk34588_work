// Mac 上跑：./build-mac/n9_mac_tests <H.264 文件，例如 rk_test_data/aaa.264> <输出目录>
// 假平台（tests/fake_gb_platform.h）在本机 UDP 上扮演 WVP；设备在另一个线程里跑真正的 GbDeviceSession。
// 输出目录里留两份文件给 ffprobe 复查：n9_test_mux.ps（直接封装）、n9_test_rtp.ps（RTP 收到的负载拼起来）
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/md5_hex.h"
#include "fake_gb_platform.h"
#include "gb28181/gb_device_session.h"
#include "gb28181/manscdp_xml.h"
#include "gb28181/sdp_offer.h"
#include "ps/ps_muxer.h"
#include "source/annexb_frame_builder.h"
#include "source/file_access_unit_source.h"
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
    explicit DeviceRunner(const GbDeviceConfig &config, AccessUnitSourceFactory sourceFactory = nullptr)
        : session(config) {
        session.setSourceFactory(std::move(sourceFactory));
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

// ---------- 第 37 周 ----------

static std::string g_inputPath;
static std::string g_outputDir;

// 按 PS 语法从头走到尾：每一段都必须以起始码开头、长度对得上，最后正好停在文件末尾。
// 同时把视频 PES 的负载拼起来（= 原来的 Annex-B），统计各种头的个数，校验 PSM 的 CRC
struct PsWalkResult {
    bool isWellFormed = false;
    int packHeaderCount = 0;
    int systemHeaderCount = 0;
    int psmCount = 0;
    int psmCrcErrorCount = 0;
    int pesCount = 0;
    int pesWithPtsCount = 0;
    std::vector<uint8_t> elementaryStream;
    std::vector<uint64_t> ptsList;
};

static PsWalkResult walkPs(const std::vector<uint8_t> &psBytes) {
    PsWalkResult result;
    size_t position = 0;
    while (position + 4 <= psBytes.size()) {
        if (psBytes[position] != 0 || psBytes[position + 1] != 0 || psBytes[position + 2] != 1) {
            std::printf("  位置 %zu 不是起始码\n", position);
            return result;
        }
        const uint8_t streamId = psBytes[position + 3];
        if (streamId == ps_start_code::kPackHeader) {
            if (position + 14 > psBytes.size() || (psBytes[position + 4] & 0xC0) != 0x40) {
                return result;
            }
            ++result.packHeaderCount;
            position += 14 + (psBytes[position + 13] & 0x07);
            continue;
        }
        if (position + 6 > psBytes.size()) {
            return result;
        }
        const size_t lengthField = (static_cast<size_t>(psBytes[position + 4]) << 8) | psBytes[position + 5];
        const size_t sectionEnd = position + 6 + lengthField;
        if (sectionEnd > psBytes.size()) {
            return result;
        }
        if (streamId == ps_start_code::kSystemHeader) {
            ++result.systemHeaderCount;
        } else if (streamId == ps_start_code::kProgramStreamMap) {
            ++result.psmCount;
            if (computeMpegCrc32(psBytes.data() + position, sectionEnd - position) != 0) {
                ++result.psmCrcErrorCount;
            }
        } else if (streamId == ps_start_code::kVideoStream) {
            ++result.pesCount;
            const uint8_t ptsDtsFlags = psBytes[position + 7] >> 6;
            const size_t headerDataBytes = psBytes[position + 8];
            if (ptsDtsFlags == 2) {
                const uint8_t *ptsBytes = psBytes.data() + position + 9;
                const uint64_t pts = (static_cast<uint64_t>((ptsBytes[0] >> 1) & 0x07) << 30) |
                                     (static_cast<uint64_t>(ptsBytes[1]) << 22) |
                                     (static_cast<uint64_t>(ptsBytes[2] >> 1) << 15) |
                                     (static_cast<uint64_t>(ptsBytes[3]) << 7) | (ptsBytes[4] >> 1);
                result.ptsList.push_back(pts);
                ++result.pesWithPtsCount;
            }
            const size_t payloadBegin = position + 9 + headerDataBytes;
            result.elementaryStream.insert(result.elementaryStream.end(), psBytes.begin() + payloadBegin,
                                           psBytes.begin() + sectionEnd);
        } else {
            std::printf("  不认识的 stream_id 0x%02X\n", streamId);
            return result;
        }
        position = sectionEnd;
    }
    result.isWellFormed = position == psBytes.size();
    return result;
}

static void writeBytesToFile(const std::string &filePath, const std::vector<uint8_t> &bytes) {
    std::ofstream outputFile(filePath, std::ios::binary);
    outputFile.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

static void testPsMuxer() {
    std::printf("[PS 封装：%s]\n", g_inputPath.c_str());
    FileAccessUnitSource source;
    CHECK(source.open(g_inputPath, 0, false));
    PsMuxer muxer;
    AccessUnit unit;
    std::vector<uint8_t> annexBBytes;
    std::vector<uint8_t> allAnnexB;
    std::vector<uint8_t> psBytes;
    int frameCount = 0;
    int keyFrameCount = 0;
    while (source.readNextAccessUnit(unit) == SourceReadResult::Ok) {
        buildAnnexBFrame(unit, source.getParameterSets(), annexBBytes);
        allAnnexB.insert(allAnnexB.end(), annexBBytes.begin(), annexBBytes.end());
        muxer.muxVideoFrame(annexBBytes.data(), annexBBytes.size(), frameCount * 1000000LL / 30, unit.isKeyFrame,
                            psBytes);
        keyFrameCount += unit.isKeyFrame ? 1 : 0;
        ++frameCount;
    }
    const PsWalkResult walkResult = walkPs(psBytes);
    std::printf("  %d 帧（关键帧 %d）→ PS %zu 字节，PES %d 个\n", frameCount, keyFrameCount, psBytes.size(),
                walkResult.pesCount);
    CHECK(walkResult.isWellFormed);
    CHECK(walkResult.packHeaderCount == frameCount);
    CHECK(walkResult.systemHeaderCount == keyFrameCount);
    CHECK(walkResult.psmCount == keyFrameCount);
    CHECK(walkResult.psmCrcErrorCount == 0);
    CHECK(walkResult.pesWithPtsCount == frameCount);
    CHECK(walkResult.pesCount > frameCount); // 大的 I 帧会拆成几个 PES
    CHECK(walkResult.elementaryStream == allAnnexB);
    CHECK(walkResult.ptsList.size() >= 2 && walkResult.ptsList[1] - walkResult.ptsList[0] == 3000);
    writeBytesToFile(g_outputDir + "/n9_test_mux.ps", psBytes);
}

static void testSdp() {
    std::printf("[SDP]\n");
    // WVP 发的 INVITE 里 SDP 的样子（推断：按 GB28181 附录和 WVP 源码常见写法拼的，M3a 抓包核对）
    const std::string offerText = "v=0\r\n"
                                  "o=34020000002000000001 0 0 IN IP4 192.168.1.10\r\n"
                                  "s=Play\r\n"
                                  "c=IN IP4 192.168.1.10\r\n"
                                  "t=0 0\r\n"
                                  "m=video 30000 RTP/AVP 96 97 98 99\r\n"
                                  "a=recvonly\r\n"
                                  "a=rtpmap:96 PS/90000\r\n"
                                  "a=rtpmap:98 H264/90000\r\n"
                                  "y=0200000001\r\n";
    SdpOffer offer;
    CHECK(parseSdpOffer(offerText, offer));
    CHECK(offer.sessionName == "Play");
    CHECK(offer.mediaReceiverIp == "192.168.1.10");
    CHECK(offer.mediaReceiverPort == 30000);
    CHECK(!offer.isTcpRequested);
    CHECK(offer.ssrcDecimal == "0200000001");
    uint32_t ssrc = 0;
    CHECK(parseSsrcDecimal(offer.ssrcDecimal, ssrc) && ssrc == 200000001);

    SdpOffer tcpOffer;
    CHECK(parseSdpOffer("v=0\nc=IN IP4 1.2.3.4\nm=video 0 TCP/RTP/AVP 96\na=setup:passive\ny=0100000002\n", tcpOffer) ==
          false); // 端口 0 不合法
    CHECK(parseSdpOffer("v=0\nc=IN IP4 1.2.3.4\nm=video 40000 TCP/RTP/AVP 96\na=setup:passive\n", tcpOffer));
    CHECK(tcpOffer.isTcpRequested);

    GbDeviceConfig config = makeTestConfig(5060, "x");
    const std::string answerText = buildSdpAnswer(config, "10.0.0.2", 30000, "0200000001");
    CHECK(answerText.find("m=video 30000 RTP/AVP 96\r\n") != std::string::npos);
    CHECK(answerText.find("a=sendonly\r\n") != std::string::npos);
    CHECK(answerText.find("a=rtpmap:96 PS/90000\r\n") != std::string::npos);
    CHECK(answerText.find("y=0200000001\r\n") != std::string::npos);
    CHECK(answerText.find("c=IN IP4 10.0.0.2\r\n") != std::string::npos);
}

// 假的 ZLM：收 RTP，记下每个包的头和负载
class FakeRtpReceiver {
public:
    struct PacketInfo {
        uint8_t payloadType;
        bool isMarker;
        uint16_t sequenceNumber;
        uint32_t timestamp;
        uint32_t ssrc;
        std::vector<uint8_t> payload;
    };
    bool open() { return transport.bindLocalPort(0); }
    int getLocalPort() const { return transport.getLocalPort(); }
    void start() {
        receiveThread = std::thread([this] {
            while (!isStopRequested) {
                std::string datagram;
                std::string senderIp;
                int senderPort = 0;
                if (!transport.receive(20, datagram, senderIp, senderPort) || datagram.size() < 12) {
                    continue;
                }
                const auto *bytes = reinterpret_cast<const uint8_t *>(datagram.data());
                PacketInfo info;
                info.payloadType = bytes[1] & 0x7F;
                info.isMarker = (bytes[1] & 0x80) != 0;
                info.sequenceNumber = static_cast<uint16_t>((bytes[2] << 8) | bytes[3]);
                info.timestamp = (static_cast<uint32_t>(bytes[4]) << 24) | (bytes[5] << 16) | (bytes[6] << 8) | bytes[7];
                info.ssrc = (static_cast<uint32_t>(bytes[8]) << 24) | (bytes[9] << 16) | (bytes[10] << 8) | bytes[11];
                info.payload.assign(bytes + 12, bytes + datagram.size());
                std::lock_guard<std::mutex> lock(packetMutex);
                packets.push_back(std::move(info));
            }
        });
    }
    void stop() {
        isStopRequested = true;
        if (receiveThread.joinable()) {
            receiveThread.join();
        }
    }
    ~FakeRtpReceiver() { stop(); }
    size_t getPacketCount() {
        std::lock_guard<std::mutex> lock(packetMutex);
        return packets.size();
    }
    std::vector<PacketInfo> takePackets() {
        std::lock_guard<std::mutex> lock(packetMutex);
        return std::move(packets);
    }

private:
    SipUdpTransport transport; // 借用：就是个 UDP socket
    std::thread receiveThread;
    std::atomic<bool> isStopRequested{false};
    std::mutex packetMutex;
    std::vector<PacketInfo> packets;
};

static SipMessage buildPlatformRequest(FakeGbPlatform &platform, const std::string &method, const std::string &callId,
                                       int cseqNumber, const std::string &toTag = "") {
    SipMessage request;
    request.isRequest = true;
    request.method = method;
    request.requestUri = "sip:34020000001310000001@127.0.0.1:" + std::to_string(platform.devicePort);
    request.addHeader("Via", "SIP/2.0/UDP 127.0.0.1:" + std::to_string(platform.getLocalPort()) +
                                 ";rport;branch=z9hG4bK" + makeRandomHexText(10));
    request.addHeader("From", "<sip:34020000002000000001@3402000000>;tag=platform1");
    request.addHeader("To", "<sip:34020000001310000001@3402000000>" + (toTag.empty() ? "" : ";tag=" + toTag));
    request.addHeader("Call-ID", callId);
    request.addHeader("CSeq", std::to_string(cseqNumber) + " " + method);
    request.addHeader("Max-Forwards", "70");
    return request;
}

static std::string buildTestOffer(int rtpPort, bool isTcp) {
    return std::string("v=0\r\no=34020000002000000001 0 0 IN IP4 127.0.0.1\r\ns=Play\r\nc=IN IP4 127.0.0.1\r\nt=0 0\r\n") +
           "m=video " + std::to_string(rtpPort) + (isTcp ? " TCP/RTP/AVP 96\r\na=setup:passive\r\n" : " RTP/AVP 96\r\n") +
           "a=recvonly\r\na=rtpmap:96 PS/90000\r\ny=0200000001\r\n";
}

static bool isResponseTo(const SipMessage &message, const std::string &callId, int statusCode) {
    return !message.isRequest && message.getCallId() == callId && message.statusCode == statusCode;
}

static void testCatalogAndInvite() {
    std::printf("[Catalog + INVITE/ACK/推流/BYE + 重复 INVITE + TCP 回 488 + 不回 ACK]\n");
    FakeGbPlatform platform;
    CHECK(platform.open(0));
    FakeRtpReceiver rtpReceiver;
    CHECK(rtpReceiver.open());
    rtpReceiver.start();

    GbDeviceConfig config = makeTestConfig(platform.getLocalPort(), "12345678");
    config.keepaliveIntervalSeconds = 60;
    config.localRtpPort = 0; // 让系统挑
    config.ackTimeoutMs = 2000;
    const std::string inputPath = g_inputPath;
    DeviceRunner runner(config, [inputPath] {
        auto sourcePtr = std::make_unique<FileAccessUnitSource>();
        return sourcePtr->open(inputPath, 30, true) ? std::unique_ptr<AccessUnitSource>(std::move(sourcePtr)) : nullptr;
    });
    CHECK(platform.pumpUntil([&] { return platform.registerOkCount == 1; }, 3000));

    // 1. Catalog 查询 → 200 + Catalog 响应 MESSAGE
    SipMessage catalogQuery = buildPlatformRequest(platform, "MESSAGE", "catalog-1", 20);
    catalogQuery.requestUri = "sip:34020000001320000001@3402000000";
    catalogQuery.addHeader("Content-Type", kManscdpContentType);
    catalogQuery.body = "<?xml version=\"1.0\"?>\r\n<Query>\r\n<CmdType>Catalog</CmdType>\r\n<SN>17</SN>\r\n"
                        "<DeviceID>34020000001320000001</DeviceID>\r\n</Query>\r\n";
    platform.sendToDevice(catalogQuery);
    SipMessage received;
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "catalog-1", 200); }, 2000, received));
    CHECK(platform.takeFromInbox(
        [](const SipMessage &m) { return m.isRequest && getXmlElementText(m.body, "CmdType") == "Catalog"; }, 2000,
        received));
    CHECK(getXmlElementText(received.body, "SN") == "17");
    CHECK(getXmlElementText(received.body, "SumNum") == "1");
    CHECK(received.body.find("<DeviceID>34020000001310000001</DeviceID>") != std::string::npos);
    CHECK(getXmlElementText(received.body, "Status") == "ON");
    platform.reply(received, 200, "OK");

    // 2. INVITE → 100 + 200（SDP 带 y=）；重复 INVITE → 再给一次 200；ACK → 推流
    SipMessage invite = buildPlatformRequest(platform, "INVITE", "invite-1", 1);
    invite.addHeader("Content-Type", "APPLICATION/SDP");
    invite.addHeader("Subject", "34020000001310000001:0200000001,34020000002000000001:0");
    invite.body = buildTestOffer(rtpReceiver.getLocalPort(), false);
    platform.sendToDevice(invite);
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-1", 100); }, 2000, received));
    SipMessage inviteOk;
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-1", 200); }, 2000, inviteOk));
    CHECK(inviteOk.body.find("y=0200000001") != std::string::npos);
    CHECK(inviteOk.body.find("a=sendonly") != std::string::npos);
    const std::string deviceToTag = getHeaderParameter(inviteOk.getHeader("To"), "tag");
    CHECK(!deviceToTag.empty());
    platform.sendToDevice(invite); // 重复
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-1", 200); }, 2000, received));
    CHECK(getHeaderParameter(received.getHeader("To"), "tag") == deviceToTag); // 同一份 200
    CHECK(rtpReceiver.getPacketCount() == 0); // 没 ACK 不推

    platform.sendToDevice(buildPlatformRequest(platform, "ACK", "invite-1", 1, deviceToTag));
    platform.pumpUntil([] { return false; }, 3000); // 推 3 秒
    CHECK(rtpReceiver.getPacketCount() > 100);

    // 3. 推流中再来一个别的 INVITE → 486
    SipMessage secondInvite = buildPlatformRequest(platform, "INVITE", "invite-2", 1);
    secondInvite.body = buildTestOffer(rtpReceiver.getLocalPort(), false);
    platform.sendToDevice(secondInvite);
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-2", 486); }, 2000, received));

    // 4. BYE → 200，之后不再有 RTP
    platform.sendToDevice(buildPlatformRequest(platform, "BYE", "invite-1", 2, deviceToTag));
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-1", 200); }, 2000, received));
    CHECK(received.getCSeqMethod() == "BYE");
    platform.pumpUntil([] { return false; }, 300);
    const size_t packetCountAfterBye = rtpReceiver.getPacketCount();
    platform.pumpUntil([] { return false; }, 700);
    CHECK(rtpReceiver.getPacketCount() == packetCountAfterBye);

    // 5. 检查收到的 RTP
    std::vector<FakeRtpReceiver::PacketInfo> packets = rtpReceiver.takePackets();
    bool isSequenceContinuous = true;
    bool areHeadersRight = true;
    int markerCount = 0;
    std::vector<uint8_t> psBytes;
    size_t lastMarkerEnd = 0;
    std::map<uint32_t, int> packetCountPerTimestamp;
    for (size_t i = 0; i < packets.size(); ++i) {
        const auto &packet = packets[i];
        areHeadersRight = areHeadersRight && packet.payloadType == 96 && packet.ssrc == 200000001 &&
                          packet.payload.size() <= 1400;
        if (i > 0) {
            isSequenceContinuous =
                isSequenceContinuous && packet.sequenceNumber == static_cast<uint16_t>(packets[i - 1].sequenceNumber + 1);
            // 同一帧时间戳相同，换帧前一个包必须是 M=1
            if (packet.timestamp != packets[i - 1].timestamp && !packets[i - 1].isMarker) {
                areHeadersRight = false;
            }
        }
        ++packetCountPerTimestamp[packet.timestamp];
        psBytes.insert(psBytes.end(), packet.payload.begin(), packet.payload.end());
        if (packet.isMarker) {
            ++markerCount;
            lastMarkerEnd = psBytes.size();
        }
    }
    psBytes.resize(lastMarkerEnd); // BYE 可能把最后一帧截在中间
    std::printf("  收到 RTP %zu 包，%d 帧，PS %zu 字节\n", packets.size(), markerCount, psBytes.size());
    CHECK(areHeadersRight);
    CHECK(isSequenceContinuous);
    CHECK(markerCount >= 60 && markerCount <= 120); // 3 秒多一点，30 fps
    CHECK(static_cast<int>(packetCountPerTimestamp.size()) >= markerCount);
    const PsWalkResult walkResult = walkPs(psBytes);
    CHECK(walkResult.isWellFormed);
    CHECK(walkResult.packHeaderCount == markerCount);
    CHECK(walkResult.psmCount >= 1); // 第一帧是 IDR
    // 收到的码流 = 源文件开头那么多帧
    FileAccessUnitSource source;
    source.open(g_inputPath, 0, false);
    std::vector<uint8_t> expectedAnnexB;
    std::vector<uint8_t> annexBBytes;
    AccessUnit unit;
    for (int frameIndex = 0; frameIndex < markerCount && source.readNextAccessUnit(unit) == SourceReadResult::Ok;
         ++frameIndex) {
        buildAnnexBFrame(unit, source.getParameterSets(), annexBBytes);
        expectedAnnexB.insert(expectedAnnexB.end(), annexBBytes.begin(), annexBBytes.end());
    }
    CHECK(walkResult.elementaryStream == expectedAnnexB);
    writeBytesToFile(g_outputDir + "/n9_test_rtp.ps", psBytes);

    // 6. 要 TCP → 488
    SipMessage tcpInvite = buildPlatformRequest(platform, "INVITE", "invite-tcp", 1);
    tcpInvite.body = buildTestOffer(40000, true);
    platform.sendToDevice(tcpInvite);
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-tcp", 488); }, 2000, received));

    // 7. 回了 200 平台一直不 ACK → 设备重发 200，2 秒后放弃，不推流；之后还能接新的点播
    SipMessage noAckInvite = buildPlatformRequest(platform, "INVITE", "invite-noack", 1);
    noAckInvite.body = buildTestOffer(rtpReceiver.getLocalPort(), false);
    platform.sendToDevice(noAckInvite);
    int okCount = 0;
    platform.pumpUntil(
        [&] {
            for (auto iterator = platform.inbox.begin(); iterator != platform.inbox.end();) {
                if (isResponseTo(*iterator, "invite-noack", 200)) {
                    ++okCount;
                    iterator = platform.inbox.erase(iterator);
                } else {
                    ++iterator;
                }
            }
            return false;
        },
        3000);
    std::printf("  不回 ACK：3 秒内收到 200 共 %d 次\n", okCount);
    CHECK(okCount >= 3); // 0.5、1.5 秒各重发一次（T1 翻倍）
    CHECK(rtpReceiver.getPacketCount() == 0);
    SipMessage laterInvite = buildPlatformRequest(platform, "INVITE", "invite-later", 1);
    laterInvite.body = buildTestOffer(rtpReceiver.getLocalPort(), false);
    platform.sendToDevice(laterInvite);
    CHECK(platform.takeFromInbox([](const SipMessage &m) { return isResponseTo(m, "invite-later", 200); }, 2000,
                                 received)); // 不是 486：上一个已经清掉了

    std::thread stopThread([&] { runner.stopAndJoin(); });
    platform.pumpUntil([&] { return platform.unregisterOkCount == 1; }, 4000);
    stopThread.join();
    rtpReceiver.stop();
    CHECK(runner.session.getPushStartCount() == 1);
    CHECK(!runner.session.isPushing());
}

int main(int argc, char **argv) {
    testMd5();
    testDigest();
    testSipMessage();
    testRegisterAndKeepalive(true);
    testRegisterAndKeepalive(false);
    testWrongPassword();
    testPlatformDown();
    testSdp();
    if (argc >= 3) {
        g_inputPath = argv[1];
        g_outputDir = argv[2];
        testPsMuxer();
        testCatalogAndInvite();
    } else {
        std::printf("\n没给 H.264 文件和输出目录，跳过 PS 封装和点播测试\n");
    }
    std::printf("\n%s：失败 %d 条\n", g_failedCount == 0 ? "全部通过" : "有失败", g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
