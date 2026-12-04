// 测试用的假 ONVIF 摄像头（没有真 IPC 时用）：
// ① 在 3702 端口收 WS-Discovery Probe（组播 239.255.255.250 和单播都收），回 ProbeMatch；
// ② 一个最小的 HTTP 服务，回 GetSystemDateAndTime / GetCapabilities / GetProfiles / GetStreamUri；
// ③ GetProfiles、GetStreamUri 要 WS-Security：校验 PasswordDigest、Created 和设备时钟差不超过 --max-skew-seconds、
//    同一个 nonce 不能用两次（防重放）。不通过回 HTTP 400 + SOAP Fault（Subcode ter:NotAuthorized）。
// 报文格式按 ONVIF 规范的常见写法，命名空间前缀故意用 tds:/trt:/tt:，检验客户端是按 local-name 解析的（推断：真 IPC 的样子以抓包为准）
// 用法：fake_onvif_device [--http-port 8899] [--advertise-ip 127.0.0.1] [--user admin] [--password n8pass]
//        [--clock-offset-seconds 0] [--max-skew-seconds 300] [--main-rtsp URL] [--sub-rtsp URL] [--run-seconds 0]
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <set>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "onvif/ws_security_token.h"

static const char *kTag = "FakeIpc";

struct FakeDeviceOptions {
    int httpPort = 8899;
    std::string advertiseIp = "127.0.0.1";
    std::string userName = "admin";
    std::string password = "n8pass";
    int64_t clockOffsetSeconds = 0; // 假设备的时钟比真实时间快多少秒（测试客户端有没有用 GetSystemDateAndTime 校正）
    int64_t maxSkewSeconds = 300;
    std::string mainRtspUrl = "rtsp://127.0.0.1:8554/live/n8main";
    std::string subRtspUrl = "rtsp://127.0.0.1:8554/live/n8sub";
    int runSeconds = 0;
};

namespace {

// 找 <前缀:名字 ...>文字</前缀:名字> 或 <名字>文字</名字> 里的文字（测试工具，不做完整 XML 解析）
std::string findElementText(const std::string &xml, const std::string &localName) {
    size_t searchFrom = 0;
    while (true) {
        size_t tagStart = xml.find('<', searchFrom);
        if (tagStart == std::string::npos) {
            return "";
        }
        size_t nameEnd = xml.find_first_of(" >/", tagStart + 1);
        if (nameEnd == std::string::npos) {
            return "";
        }
        std::string qualifiedName = xml.substr(tagStart + 1, nameEnd - tagStart - 1);
        const size_t colonPosition = qualifiedName.find(':');
        const std::string tagLocalName = colonPosition == std::string::npos ? qualifiedName : qualifiedName.substr(colonPosition + 1);
        if (tagLocalName == localName && xml[tagStart + 1] != '/') {
            const size_t contentStart = xml.find('>', nameEnd);
            if (contentStart != std::string::npos && xml[contentStart - 1] != '/') {
                const size_t contentEnd = xml.find("</", contentStart);
                return xml.substr(contentStart + 1, contentEnd - contentStart - 1);
            }
            return "";
        }
        searchFrom = nameEnd;
    }
}

bool containsElement(const std::string &xml, const std::string &localName) {
    return xml.find(":" + localName) != std::string::npos || xml.find("<" + localName) != std::string::npos;
}

const char *kEnvelopeHead =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://www.w3.org/2003/05/soap-envelope\" "
    "xmlns:tds=\"http://www.onvif.org/ver10/device/wsdl\" xmlns:trt=\"http://www.onvif.org/ver10/media/wsdl\" "
    "xmlns:tt=\"http://www.onvif.org/ver10/schema\" xmlns:ter=\"http://www.onvif.org/ver10/error\"><SOAP-ENV:Body>";
const char *kEnvelopeTail = "</SOAP-ENV:Body></SOAP-ENV:Envelope>";

std::string buildProfileXml(const char *token, const char *name, int width, int height) {
    char xml[1024];
    std::snprintf(xml, sizeof(xml),
                  "<trt:Profiles token=\"%s\" fixed=\"true\"><tt:Name>%s</tt:Name>"
                  "<tt:VideoEncoderConfiguration token=\"VideoEncoder_%s\"><tt:Name>%s</tt:Name><tt:UseCount>1</tt:UseCount>"
                  "<tt:Encoding>H264</tt:Encoding><tt:Resolution><tt:Width>%d</tt:Width><tt:Height>%d</tt:Height></tt:Resolution>"
                  "<tt:Quality>4</tt:Quality></tt:VideoEncoderConfiguration></trt:Profiles>",
                  token, name, token, name, width, height);
    return xml;
}

class FakeOnvifDevice {
public:
    explicit FakeOnvifDevice(FakeDeviceOptions requestedOptions) : options(std::move(requestedOptions)) {}

    bool open() {
        // UDP 3702：组播和单播的 Probe 都从这里进来
        discoverySocketFd = socket(AF_INET, SOCK_DGRAM, 0);
        const int reuse = 1;
        setsockopt(discoverySocketFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
        setsockopt(discoverySocketFd, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#endif
        sockaddr_in bindAddress = {};
        bindAddress.sin_family = AF_INET;
        bindAddress.sin_port = htons(3702);
        bindAddress.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(discoverySocketFd, reinterpret_cast<sockaddr *>(&bindAddress), sizeof(bindAddress)) != 0) {
            LOGE(kTag, "绑定 UDP 3702 失败：%s", strerror(errno));
            return false;
        }
        ip_mreq membership = {};
        inet_pton(AF_INET, "239.255.255.250", &membership.imr_multiaddr);
        membership.imr_interface.s_addr = htonl(INADDR_ANY);
        if (setsockopt(discoverySocketFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof(membership)) != 0) {
            LOGW(kTag, "加入组播组失败（%s）：只能收单播 Probe（只有 lo 的板子上就是这样）", strerror(errno));
        }
        // TCP：HTTP 服务
        httpListenFd = socket(AF_INET, SOCK_STREAM, 0);
        setsockopt(httpListenFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        bindAddress.sin_port = htons(static_cast<uint16_t>(options.httpPort));
        if (bind(httpListenFd, reinterpret_cast<sockaddr *>(&bindAddress), sizeof(bindAddress)) != 0 || listen(httpListenFd, 8) != 0) {
            LOGE(kTag, "HTTP 监听 %d 失败：%s", options.httpPort, strerror(errno));
            return false;
        }
        LOGI(kTag, "假 IPC 起来了：WS-Discovery UDP 3702，设备服务 %s；账号 %s，时钟偏 %lld 秒，允许 Created 偏差 %lld 秒",
             getDeviceServiceUrl().c_str(), options.userName.c_str(), static_cast<long long>(options.clockOffsetSeconds),
             static_cast<long long>(options.maxSkewSeconds));
        return true;
    }

    void run() {
        const int64_t startUs = getSteadyTimeUs();
        while (!isStopRequested() && (options.runSeconds <= 0 || getSteadyTimeUs() - startUs < int64_t{options.runSeconds} * 1000000)) {
            pollfd pollEntries[2] = {{discoverySocketFd, POLLIN, 0}, {httpListenFd, POLLIN, 0}};
            if (poll(pollEntries, 2, 200) <= 0) {
                continue;
            }
            if (pollEntries[0].revents & POLLIN) {
                handleProbe();
            }
            if (pollEntries[1].revents & POLLIN) {
                handleHttpConnection();
            }
        }
        LOGI(kTag, "退出：回了 %d 个 ProbeMatch、%d 个 SOAP 请求（鉴权失败 %d 次）", probeMatchCount, soapRequestCount, authFailureCount);
    }

private:
    std::string getDeviceServiceUrl() const {
        return "http://" + options.advertiseIp + ":" + std::to_string(options.httpPort) + "/onvif/device_service";
    }
    int64_t getDeviceNowSeconds() const { return getUnixTimeSeconds() + options.clockOffsetSeconds; }

    void handleProbe() {
        char receiveBuffer[65536];
        sockaddr_in sender = {};
        socklen_t senderLength = sizeof(sender);
        const ssize_t receivedBytes = recvfrom(discoverySocketFd, receiveBuffer, sizeof(receiveBuffer), 0,
                                               reinterpret_cast<sockaddr *>(&sender), &senderLength);
        const std::string probeText(receiveBuffer, receivedBytes > 0 ? static_cast<size_t>(receivedBytes) : 0);
        if (!containsElement(probeText, "Probe") || probeText.find("NetworkVideoTransmitter") == std::string::npos) {
            return;
        }
        const std::string relatesTo = findElementText(probeText, "MessageID");
        const std::string probeMatchText =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://www.w3.org/2003/05/soap-envelope\" "
            "xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsdd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\" "
            "xmlns:tdn=\"http://www.onvif.org/ver10/network/wsdl\"><SOAP-ENV:Header>"
            "<wsa:MessageID>uuid:n8-fake-match</wsa:MessageID><wsa:RelatesTo>" + relatesTo + "</wsa:RelatesTo>"
            "<wsa:To>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</wsa:To>"
            "<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</wsa:Action></SOAP-ENV:Header>"
            "<SOAP-ENV:Body><wsdd:ProbeMatches><wsdd:ProbeMatch><wsa:EndpointReference>"
            "<wsa:Address>urn:uuid:5f5a69c2-e0ae-504f-829b-00000000n8f1</wsa:Address></wsa:EndpointReference>"
            "<wsdd:Types>tdn:NetworkVideoTransmitter</wsdd:Types>"
            "<wsdd:Scopes>onvif://www.onvif.org/type/video_encoder onvif://www.onvif.org/name/N8FakeIPC "
            "onvif://www.onvif.org/hardware/N8-FAKE onvif://www.onvif.org/Profile/Streaming</wsdd:Scopes>"
            "<wsdd:XAddrs>" + getDeviceServiceUrl() + "</wsdd:XAddrs><wsdd:MetadataVersion>1</wsdd:MetadataVersion>"
            "</wsdd:ProbeMatch></wsdd:ProbeMatches></SOAP-ENV:Body></SOAP-ENV:Envelope>";
        // 回给 Probe 的源地址和源端口（单播）
        sendto(discoverySocketFd, probeMatchText.data(), probeMatchText.size(), 0, reinterpret_cast<sockaddr *>(&sender), senderLength);
        ++probeMatchCount;
        char senderIp[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &sender.sin_addr, senderIp, sizeof(senderIp));
        LOGI(kTag, "收到 Probe（%s:%d），回 ProbeMatch", senderIp, ntohs(sender.sin_port));
    }

    // 校验 UsernameToken；返回空串 = 通过，否则是失败原因
    std::string verifyUsernameToken(const std::string &requestXml) {
        const std::string userName = findElementText(requestXml, "Username");
        const std::string digestText = findElementText(requestXml, "Password");
        const std::string nonceText = findElementText(requestXml, "Nonce");
        const std::string createdText = findElementText(requestXml, "Created");
        if (userName.empty() || digestText.empty() || nonceText.empty() || createdText.empty()) {
            return "没有 UsernameToken";
        }
        std::vector<uint8_t> nonceBytes;
        if (userName != options.userName || !decodeBase64(nonceText, nonceBytes) ||
            computePasswordDigest(nonceBytes, createdText, options.password) != digestText) {
            return "用户名或 PasswordDigest 不对";
        }
        int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
        if (std::sscanf(createdText.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second) != 6) {
            return "Created 格式不对";
        }
        const int64_t skewSeconds = makeUnixTimeFromUtc(year, month, day, hour, minute, second) - getDeviceNowSeconds();
        if (skewSeconds > options.maxSkewSeconds || skewSeconds < -options.maxSkewSeconds) {
            return "Created 和设备时钟差 " + std::to_string(skewSeconds) + " 秒";
        }
        if (!usedNonces.insert(nonceText).second) {
            return "nonce 重复使用（重放）";
        }
        return "";
    }

    std::string handleSoap(const std::string &requestXml, int &httpStatus) {
        httpStatus = 200;
        ++soapRequestCount;
        if (containsElement(requestXml, "GetSystemDateAndTime")) {
            const int64_t nowSeconds = getDeviceNowSeconds();
            const time_t timeValue = static_cast<time_t>(nowSeconds);
            tm utcTime = {};
            gmtime_r(&timeValue, &utcTime);
            char body[768];
            std::snprintf(body, sizeof(body),
                          "<tds:GetSystemDateAndTimeResponse><tds:SystemDateAndTime><tt:DateTimeType>Manual</tt:DateTimeType>"
                          "<tt:DaylightSavings>false</tt:DaylightSavings><tt:TimeZone><tt:TZ>CST-8</tt:TZ></tt:TimeZone>"
                          "<tt:UTCDateTime><tt:Time><tt:Hour>%d</tt:Hour><tt:Minute>%d</tt:Minute><tt:Second>%d</tt:Second></tt:Time>"
                          "<tt:Date><tt:Year>%d</tt:Year><tt:Month>%d</tt:Month><tt:Day>%d</tt:Day></tt:Date></tt:UTCDateTime>"
                          "</tds:SystemDateAndTime></tds:GetSystemDateAndTimeResponse>",
                          utcTime.tm_hour, utcTime.tm_min, utcTime.tm_sec, utcTime.tm_year + 1900, utcTime.tm_mon + 1, utcTime.tm_mday);
            return std::string(kEnvelopeHead) + body + kEnvelopeTail;
        }
        if (containsElement(requestXml, "GetCapabilities")) {
            return std::string(kEnvelopeHead) + "<tds:GetCapabilitiesResponse><tds:Capabilities><tt:Media><tt:XAddr>http://" +
                   options.advertiseIp + ":" + std::to_string(options.httpPort) +
                   "/onvif/media_service</tt:XAddr><tt:StreamingCapabilities><tt:RTP_TCP>true</tt:RTP_TCP>"
                   "</tt:StreamingCapabilities></tt:Media></tds:Capabilities></tds:GetCapabilitiesResponse>" + kEnvelopeTail;
        }
        const bool isProfilesRequest = containsElement(requestXml, "GetProfiles");
        const bool isStreamUriRequest = containsElement(requestXml, "GetStreamUri");
        if (!isProfilesRequest && !isStreamUriRequest) {
            httpStatus = 400;
            return std::string(kEnvelopeHead) + "<SOAP-ENV:Fault><SOAP-ENV:Code><SOAP-ENV:Value>SOAP-ENV:Receiver</SOAP-ENV:Value>"
                   "<SOAP-ENV:Subcode><SOAP-ENV:Value>ter:ActionNotSupported</SOAP-ENV:Value></SOAP-ENV:Subcode></SOAP-ENV:Code>"
                   "</SOAP-ENV:Fault>" + kEnvelopeTail;
        }
        const std::string authFailureReason = verifyUsernameToken(requestXml);
        if (!authFailureReason.empty()) {
            ++authFailureCount;
            httpStatus = 400;
            LOGW(kTag, "鉴权失败：%s", authFailureReason.c_str());
            return std::string(kEnvelopeHead) + "<SOAP-ENV:Fault><SOAP-ENV:Code><SOAP-ENV:Value>SOAP-ENV:Sender</SOAP-ENV:Value>"
                   "<SOAP-ENV:Subcode><SOAP-ENV:Value>ter:NotAuthorized</SOAP-ENV:Value></SOAP-ENV:Subcode></SOAP-ENV:Code>"
                   "<SOAP-ENV:Reason><SOAP-ENV:Text xml:lang=\"en\">Sender not Authorized</SOAP-ENV:Text></SOAP-ENV:Reason>"
                   "</SOAP-ENV:Fault>" + kEnvelopeTail;
        }
        if (isProfilesRequest) {
            return std::string(kEnvelopeHead) + "<trt:GetProfilesResponse>" + buildProfileXml("Profile_1", "mainStream", 1920, 1080) +
                   buildProfileXml("Profile_2", "subStream", 640, 360) + "</trt:GetProfilesResponse>" + kEnvelopeTail;
        }
        const std::string profileToken = findElementText(requestXml, "ProfileToken");
        const std::string rtspUrl = profileToken == "Profile_2" ? options.subRtspUrl : options.mainRtspUrl;
        return std::string(kEnvelopeHead) + "<trt:GetStreamUriResponse><trt:MediaUri><tt:Uri>" + rtspUrl +
               "</tt:Uri><tt:InvalidAfterConnect>false</tt:InvalidAfterConnect><tt:InvalidAfterReboot>false</tt:InvalidAfterReboot>"
               "<tt:Timeout>PT0S</tt:Timeout></trt:MediaUri></trt:GetStreamUriResponse>" + kEnvelopeTail;
    }

    void handleHttpConnection() {
        const int connectionFd = accept(httpListenFd, nullptr, nullptr);
        if (connectionFd < 0) {
            return;
        }
        std::string requestText;
        char receiveBuffer[8192];
        size_t expectedTotalBytes = 0;
        while (expectedTotalBytes == 0 || requestText.size() < expectedTotalBytes) {
            pollfd pollEntry = {connectionFd, POLLIN, 0};
            if (poll(&pollEntry, 1, 2000) != 1) {
                break;
            }
            const ssize_t receivedBytes = recv(connectionFd, receiveBuffer, sizeof(receiveBuffer), 0);
            if (receivedBytes <= 0) {
                break;
            }
            requestText.append(receiveBuffer, static_cast<size_t>(receivedBytes));
            const size_t headerEnd = requestText.find("\r\n\r\n");
            const size_t lengthPosition = requestText.find("Content-Length:");
            if (headerEnd != std::string::npos && lengthPosition != std::string::npos && lengthPosition < headerEnd) {
                expectedTotalBytes = headerEnd + 4 + std::strtoul(requestText.c_str() + lengthPosition + 15, nullptr, 10);
            }
        }
        const size_t bodyStart = requestText.find("\r\n\r\n");
        int httpStatus = 400;
        const std::string responseBody = bodyStart == std::string::npos ? "" : handleSoap(requestText.substr(bodyStart + 4), httpStatus);
        const std::string responseText = "HTTP/1.1 " + std::to_string(httpStatus) + (httpStatus == 200 ? " OK" : " Bad Request") +
                                         "\r\nContent-Type: application/soap+xml; charset=utf-8\r\nContent-Length: " +
                                         std::to_string(responseBody.size()) + "\r\nConnection: close\r\n\r\n" + responseBody;
        send(connectionFd, responseText.data(), responseText.size(), 0);
        close(connectionFd);
    }

    const FakeDeviceOptions options;
    int discoverySocketFd = -1;
    int httpListenFd = -1;
    std::set<std::string> usedNonces;
    int probeMatchCount = 0;
    int soapRequestCount = 0;
    int authFailureCount = 0;
};

} // namespace

int main(int argc, char *argv[]) {
    FakeDeviceOptions options;
    for (int argIndex = 1; argIndex + 1 < argc; argIndex += 2) {
        const std::string name = argv[argIndex];
        const std::string value = argv[argIndex + 1];
        if (name == "--http-port") options.httpPort = std::atoi(value.c_str());
        else if (name == "--advertise-ip") options.advertiseIp = value;
        else if (name == "--user") options.userName = value;
        else if (name == "--password") options.password = value;
        else if (name == "--clock-offset-seconds") options.clockOffsetSeconds = std::atoll(value.c_str());
        else if (name == "--max-skew-seconds") options.maxSkewSeconds = std::atoll(value.c_str());
        else if (name == "--main-rtsp") options.mainRtspUrl = value;
        else if (name == "--sub-rtsp") options.subRtspUrl = value;
        else if (name == "--run-seconds") options.runSeconds = std::atoi(value.c_str());
        else {
            LOGE(kTag, "不认识的参数 %s", name.c_str());
            return 2;
        }
    }
    installStopSignalHandlers();
    FakeOnvifDevice device(options);
    if (!device.open()) {
        return 1;
    }
    device.run();
    return 0;
}
