#include "gb28181/sdp_offer.h"

#include "common/text_utils.h"

bool parseSdpOffer(const std::string &sdpText, SdpOffer &offer) {
    offer = SdpOffer();
    bool hasVideoMedia = false;
    size_t lineBegin = 0;
    while (lineBegin < sdpText.size()) {
        size_t lineEnd = sdpText.find('\n', lineBegin);
        if (lineEnd == std::string::npos) {
            lineEnd = sdpText.size();
        }
        const std::string line = trimSpaces(std::string_view(sdpText).substr(lineBegin, lineEnd - lineBegin));
        lineBegin = lineEnd + 1;
        if (line.size() < 2 || line[1] != '=') {
            continue;
        }
        const std::string value = line.substr(2);
        switch (line[0]) {
        case 's':
            offer.sessionName = value;
            break;
        case 'c': // c=IN IP4 192.168.1.10；会话级和媒体级都可能有，后面的覆盖前面的
            if (startsWith(value, "IN IP4 ")) {
                offer.mediaReceiverIp = trimSpaces(value.substr(7));
            }
            break;
        case 'm': { // m=video 30000 RTP/AVP 96 97 98
            if (!startsWith(value, "video ")) {
                break;
            }
            const size_t portEnd = value.find(' ', 6);
            if (portEnd == std::string::npos || !parseIntText(value.substr(6, portEnd - 6), offer.mediaReceiverPort)) {
                return false;
            }
            const size_t protocolEnd = value.find(' ', portEnd + 1);
            const std::string protocol = value.substr(portEnd + 1, protocolEnd - portEnd - 1);
            offer.isTcpRequested = offer.isTcpRequested || protocol.find("TCP") != std::string::npos;
            hasVideoMedia = true;
            break;
        }
        case 'a':
            if (startsWith(value, "setup:")) {
                offer.isTcpRequested = true; // RFC 4145：只有 TCP 媒体才有 setup
            }
            break;
        case 'y':
            offer.ssrcDecimal = value;
            break;
        default:
            break;
        }
    }
    return hasVideoMedia && !offer.mediaReceiverIp.empty() && offer.mediaReceiverPort > 0;
}

bool parseSsrcDecimal(const std::string &ssrcDecimal, uint32_t &ssrc) {
    return parseIntText(ssrcDecimal, ssrc);
}

std::string buildSdpAnswer(const GbDeviceConfig &config, const std::string &localIp, int localRtpPort,
                           const std::string &ssrcDecimal) {
    std::string sdpText = "v=0\r\n"
                          "o=" + config.channelId + " 0 0 IN IP4 " + localIp + "\r\n"
                          "s=Play\r\n"
                          "c=IN IP4 " + localIp + "\r\n"
                          "t=0 0\r\n"
                          "m=video " + std::to_string(localRtpPort) + " RTP/AVP 96\r\n"
                          "a=sendonly\r\n"           // 设备只发不收
                          "a=rtpmap:96 PS/90000\r\n";
    if (!ssrcDecimal.empty()) {
        sdpText += "y=" + ssrcDecimal + "\r\n"; // 原样带回，平台按它把收到的流对上这次点播
    }
    sdpText += "f=\r\n"; // f= 是 GB28181 加的媒体描述行，留空 = 不声明编码参数（推断，对照标准附录）
    return sdpText;
}
