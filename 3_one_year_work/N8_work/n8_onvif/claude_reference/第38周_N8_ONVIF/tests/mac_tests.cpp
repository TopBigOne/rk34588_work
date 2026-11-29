// Mac 上的单元测试：不需要网络的部分（摘要计算、HTTP 解析、报文模板、响应解析）。自写 CHECK，不引入 gtest
#include <cstdio>
#include <string>
#include <vector>

#include <libxml/parser.h>

#include "common/time_utils.h"
#include "net/http_post_client.h"
#include "onvif/onvif_media_client.h"
#include "onvif/onvif_xml.h"
#include "onvif/ws_security_token.h"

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

static void testPasswordDigest() {
    std::printf("== WS-Security PasswordDigest\n");
    // 对照值用 Python 标准库算（和这里的 OpenSSL 实现无关）：
    // base64(sha1(bytes(range(16)) + b"2026-11-29T13:45:00Z" + b"12345"))
    std::vector<uint8_t> nonceBytes;
    for (int byteIndex = 0; byteIndex < 16; ++byteIndex) {
        nonceBytes.push_back(static_cast<uint8_t>(byteIndex));
    }
    CHECK(encodeBase64(nonceBytes) == "AAECAwQFBgcICQoLDA0ODw==");
    CHECK(computePasswordDigest(nonceBytes, "2026-11-29T13:45:00Z", "12345") == "iOPYQQ0XWncZZ/Sts8o5hgFs3Rk=");
    std::vector<uint8_t> decodedBytes;
    CHECK(decodeBase64("AAECAwQFBgcICQoLDA0ODw==", decodedBytes) && decodedBytes == nonceBytes);
    CHECK(decodeBase64("YWI=", decodedBytes) && decodedBytes.size() == 2); // "ab"，一个 '='
    CHECK(!decodeBase64("abc", decodedBytes));                              // 长度不是 4 的倍数

    const UsernameToken token = makeUsernameToken("admin", "secret", 3600);
    std::vector<uint8_t> tokenNonce;
    CHECK(decodeBase64(token.nonceBase64, tokenNonce) && tokenNonce.size() == 16);
    CHECK(computePasswordDigest(tokenNonce, token.createdUtc, "secret") == token.passwordDigestBase64);
    CHECK(token.createdUtc == formatUtcTime(getUnixTimeSeconds() + 3600) ||
          token.createdUtc == formatUtcTime(getUnixTimeSeconds() + 3599)); // 跨秒边界
    CHECK(makeUsernameToken("admin", "secret", 0).nonceBase64 != makeUsernameToken("admin", "secret", 0).nonceBase64);
}

static void testTime() {
    std::printf("== UTC 时间\n");
    CHECK(formatUtcTime(0) == "1970-01-01T00:00:00Z");
    CHECK(makeUnixTimeFromUtc(2026, 11, 29, 13, 45, 0) == 1795959900); // python: calendar.timegm((2026,11,29,13,45,0))
    CHECK(formatUtcTime(1795959900) == "2026-11-29T13:45:00Z");
}

static void testHttp() {
    std::printf("== HTTP\n");
    HttpUrl url;
    CHECK(parseHttpUrl("http://192.168.1.64:8080/onvif/device_service", url) && url.host == "192.168.1.64" &&
          url.port == 8080 && url.path == "/onvif/device_service");
    CHECK(parseHttpUrl("http://10.0.0.2", url) && url.port == 80 && url.path == "/");
    CHECK(!parseHttpUrl("https://10.0.0.2/x", url));
    HttpResponse response;
    CHECK(parseHttpResponse("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", response) && response.statusCode == 200 &&
          response.body == "hello");
    CHECK(parseHttpResponse("HTTP/1.1 400 Bad Request\r\ncontent-length: 3\r\n\r\nabcdef", response) &&
          response.statusCode == 400 && response.body == "abc");
    CHECK(parseHttpResponse("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n", response) &&
          response.body == "hello world");
    CHECK(!parseHttpResponse("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort", response)); // 没收全
    CHECK(!parseHttpResponse("garbage", response));
}

static void testEnvelopes() {
    std::printf("== 请求报文\n");
    const std::string probe = buildProbeEnvelope("1234");
    CHECK(probe.find("<w:MessageID>uuid:1234</w:MessageID>") != std::string::npos);
    CHECK(probe.find("dn:NetworkVideoTransmitter") != std::string::npos);
    UsernameToken token{"admin", "Tk9OQ0U=", "2026-11-29T13:45:00Z", "RElHRVNU"};
    const std::string getStreamUri = buildGetStreamUriEnvelope(token, "Profile_1");
    CHECK(getStreamUri.find("<Username>admin</Username>") != std::string::npos);
    CHECK(getStreamUri.find("#PasswordDigest\">RElHRVNU</Password>") != std::string::npos);
    CHECK(getStreamUri.find("<ProfileToken>Profile_1</ProfileToken>") != std::string::npos);
    CHECK(buildGetSystemDateAndTimeEnvelope().find("Security") == std::string::npos); // 这一步不鉴权
    // 每份报文都是合法 XML
    for (const std::string &envelope : {probe, getStreamUri, buildGetProfilesEnvelope(token), buildGetCapabilitiesEnvelope()}) {
        xmlDoc *document = xmlReadMemory(envelope.data(), static_cast<int>(envelope.size()), "x.xml", nullptr, XML_PARSE_NONET);
        CHECK(document != nullptr);
        xmlFreeDoc(document);
    }
}

static void testResponses() {
    std::printf("== 响应解析（不同命名空间前缀）\n");
    const std::string probeMatch =
        "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:a=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" "
        "xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"><e:Header><a:RelatesTo>uuid:abc</a:RelatesTo></e:Header><e:Body>"
        "<d:ProbeMatches><d:ProbeMatch><a:EndpointReference><a:Address>urn:uuid:dev-1</a:Address></a:EndpointReference>"
        "<d:Scopes> onvif://www.onvif.org/name/IPC </d:Scopes>"
        "<d:XAddrs>http://[fe80::1]/onvif/device_service http://192.168.1.64/onvif/device_service</d:XAddrs>"
        "</d:ProbeMatch></d:ProbeMatches></e:Body></e:Envelope>";
    DiscoveredDevice device;
    CHECK(parseProbeMatch(probeMatch, device));
    CHECK(device.deviceServiceUrl == "http://[fe80::1]/onvif/device_service"); // 第一个 http:// 地址（IPv6 也算）
    CHECK(device.endpointAddress == "urn:uuid:dev-1" && device.relatesTo == "uuid:abc");
    CHECK(device.scopes == "onvif://www.onvif.org/name/IPC");
    CHECK(!parseProbeMatch("<a>not a probe match</a>", device));
    CHECK(!parseProbeMatch("<<<", device));

    const std::string profiles =
        "<env:Envelope xmlns:env=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:ns1=\"http://www.onvif.org/ver10/media/wsdl\" "
        "xmlns:ns2=\"http://www.onvif.org/ver10/schema\"><env:Body><ns1:GetProfilesResponse>"
        "<ns1:Profiles token=\"main\"><ns2:Name>Main</ns2:Name><ns2:VideoEncoderConfiguration><ns2:Name>enc</ns2:Name>"
        "<ns2:Encoding>H265</ns2:Encoding><ns2:Resolution><ns2:Width>3840</ns2:Width><ns2:Height>2160</ns2:Height></ns2:Resolution>"
        "</ns2:VideoEncoderConfiguration></ns1:Profiles>"
        "<ns1:Profiles token=\"sub\"><ns2:Name>Sub</ns2:Name></ns1:Profiles></ns1:GetProfilesResponse></env:Body></env:Envelope>";
    std::vector<MediaProfile> parsedProfiles;
    CHECK(parseProfiles(profiles, parsedProfiles) && parsedProfiles.size() == 2);
    CHECK(parsedProfiles[0].profileToken == "main" && parsedProfiles[0].profileName == "Main"); // 不能取到 VideoEncoder 里的 Name
    CHECK(parsedProfiles[0].encodingName == "H265" && parsedProfiles[0].width == 3840 && parsedProfiles[0].height == 2160);
    CHECK(parsedProfiles[1].profileToken == "sub" && parsedProfiles[1].width == 0); // 没有编码配置的 profile 也列出来

    std::string rtspUrl;
    CHECK(parseStreamUri("<E><B><x:MediaUri xmlns:x=\"u\"><y:Uri xmlns:y=\"v\">rtsp://10.0.0.5:554/ch1</y:Uri></x:MediaUri></B></E>", rtspUrl) &&
          rtspUrl == "rtsp://10.0.0.5:554/ch1");
    CHECK(!parseStreamUri("<E><MediaUri><Uri>http://x</Uri></MediaUri></E>", rtspUrl));

    int64_t deviceTime = 0;
    CHECK(parseSystemDateAndTime("<E><SystemDateAndTime><LocalDateTime><Date><Year>1999</Year></Date></LocalDateTime>"
                                 "<UTCDateTime><Time><Hour>13</Hour><Minute>45</Minute><Second>0</Second></Time>"
                                 "<Date><Year>2026</Year><Month>11</Month><Day>29</Day></Date></UTCDateTime></SystemDateAndTime></E>",
                                 deviceTime) && deviceTime == 1795959900); // 取的是 UTCDateTime，不是 LocalDateTime

    std::string mediaUrl;
    CHECK(parseMediaServiceUrl("<E><Capabilities><Device><XAddr>http://d</XAddr></Device><Media><XAddr>http://m/media</XAddr></Media>"
                               "</Capabilities></E>", mediaUrl) && mediaUrl == "http://m/media");

    CHECK(parseSoapFaultSubcode("<s:Envelope xmlns:s=\"x\"><s:Body><s:Fault><s:Code><s:Value>s:Sender</s:Value><s:Subcode>"
                                "<s:Value>ter:NotAuthorized</s:Value></s:Subcode></s:Code></s:Fault></s:Body></s:Envelope>") ==
          "ter:NotAuthorized");
    CHECK(parseSoapFaultSubcode("<E><Body><GetProfilesResponse/></Body></E>").empty());
}

static void testRtspUrl() {
    std::printf("== RTSP 地址加账号\n");
    CHECK(makeRtspUrlWithCredentials("rtsp://10.0.0.5:554/ch1", "admin", "pw") == "rtsp://admin:pw@10.0.0.5:554/ch1");
    CHECK(makeRtspUrlWithCredentials("rtsp://u:p@10.0.0.5/ch1", "admin", "pw") == "rtsp://u:p@10.0.0.5/ch1");
}

int main() {
    xmlInitParser();
    testPasswordDigest();
    testTime();
    testHttp();
    testEnvelopes();
    testResponses();
    testRtspUrl();
    xmlCleanupParser();
    std::printf("通过 %d 条，失败 %d 条\n", g_passedCount, g_failedCount);
    return g_failedCount == 0 ? 0 : 1;
}
