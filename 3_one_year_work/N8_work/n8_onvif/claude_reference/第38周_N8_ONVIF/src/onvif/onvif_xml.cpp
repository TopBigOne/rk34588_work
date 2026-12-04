#include "onvif/onvif_xml.h"

#include <cstdlib>
#include <memory>

#include <libxml/parser.h>
#include <libxml/xpath.h>

#include "common/time_utils.h"

namespace {

const char *kSoapEnvelopeHead = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                "<s:Envelope xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\">";

struct XmlDocumentDeleter {
    void operator()(xmlDoc *document) const { xmlFreeDoc(document); }
};
using XmlDocumentPtr = std::unique_ptr<xmlDoc, XmlDocumentDeleter>;
struct XPathContextDeleter {
    void operator()(xmlXPathContext *context) const { xmlXPathFreeContext(context); }
};
using XPathContextPtr = std::unique_ptr<xmlXPathContext, XPathContextDeleter>;
struct XPathObjectDeleter {
    void operator()(xmlXPathObject *object) const { xmlXPathFreeObject(object); }
};
using XPathObjectPtr = std::unique_ptr<xmlXPathObject, XPathObjectDeleter>;

// 解析一段 XML，同时建好 XPath 上下文。XML_PARSE_NONET：不去网上下载 DTD
class XmlQuery {
public:
    explicit XmlQuery(const std::string &xmlText)
        : documentPtr(xmlReadMemory(xmlText.data(), static_cast<int>(xmlText.size()), "onvif.xml", nullptr,
                                    XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING)) {
        if (documentPtr) {
            contextPtr.reset(xmlXPathNewContext(documentPtr.get()));
        }
    }
    bool isValid() const { return contextPtr != nullptr; }

    // 在 contextNode（nullptr = 整个文档）下按 XPath 找节点
    std::vector<xmlNode *> findNodes(const std::string &xpath, xmlNode *contextNode = nullptr) const {
        std::vector<xmlNode *> nodes;
        if (!contextPtr) {
            return nodes;
        }
        XPathObjectPtr resultPtr(xmlXPathNodeEval(contextNode ? contextNode : xmlDocGetRootElement(documentPtr.get()),
                                                  reinterpret_cast<const xmlChar *>(xpath.c_str()), contextPtr.get()));
        if (resultPtr && resultPtr->nodesetval) {
            for (int nodeIndex = 0; nodeIndex < resultPtr->nodesetval->nodeNr; ++nodeIndex) {
                nodes.push_back(resultPtr->nodesetval->nodeTab[nodeIndex]);
            }
        }
        return nodes;
    }

    // 第一个匹配节点的文字内容（去掉首尾空白），没有返回空串
    std::string findText(const std::string &xpath, xmlNode *contextNode = nullptr) const {
        const std::vector<xmlNode *> nodes = findNodes(xpath, contextNode);
        return nodes.empty() ? "" : getNodeText(nodes.front());
    }

    static std::string getNodeText(xmlNode *node) {
        xmlChar *content = xmlNodeGetContent(node);
        std::string text = content ? reinterpret_cast<const char *>(content) : "";
        xmlFree(content);
        const size_t firstIndex = text.find_first_not_of(" \t\r\n");
        const size_t lastIndex = text.find_last_not_of(" \t\r\n");
        return firstIndex == std::string::npos ? "" : text.substr(firstIndex, lastIndex - firstIndex + 1);
    }

    static std::string getAttribute(xmlNode *node, const char *attributeName) {
        xmlChar *value = xmlGetProp(node, reinterpret_cast<const xmlChar *>(attributeName));
        std::string text = value ? reinterpret_cast<const char *>(value) : "";
        xmlFree(value);
        return text;
    }

private:
    XmlDocumentPtr documentPtr;
    XPathContextPtr contextPtr;
};

// local-name() 拼 XPath 的小工具：element("Profiles") → *[local-name()='Profiles']
std::string element(const std::string &localName) { return "*[local-name()='" + localName + "']"; }

std::string buildSecurityHeader(const UsernameToken &token) {
    return "<s:Header><Security s:mustUnderstand=\"1\" "
           "xmlns=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd\">"
           "<UsernameToken><Username>" + token.userName + "</Username>"
           "<Password Type=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-username-token-profile-1.0#PasswordDigest\">" +
           token.passwordDigestBase64 + "</Password>"
           "<Nonce EncodingType=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-soap-message-security-1.0#Base64Binary\">" +
           token.nonceBase64 + "</Nonce>"
           "<Created xmlns=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd\">" +
           token.createdUtc + "</Created></UsernameToken></Security></s:Header>";
}

std::string wrapBody(const std::string &header, const std::string &body) {
    return std::string(kSoapEnvelopeHead) + header + "<s:Body>" + body + "</s:Body></s:Envelope>";
}

} // namespace

std::string buildProbeEnvelope(const std::string &messageUuid) {
    // Types 写 dn:NetworkVideoTransmitter：只要摄像头类设备回（NVR、门禁等其他 ONVIF 设备不回）
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
           "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" "
           "xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" "
           "xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\" "
           "xmlns:dn=\"http://www.onvif.org/ver10/network/wsdl\">"
           "<e:Header><w:MessageID>uuid:" + messageUuid + "</w:MessageID>"
           "<w:To e:mustUnderstand=\"true\">urn:schemas-xmlsoap-org:ws:2005:04:discovery</w:To>"
           "<w:Action e:mustUnderstand=\"true\">http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe</w:Action>"
           "</e:Header><e:Body><d:Probe><d:Types>dn:NetworkVideoTransmitter</d:Types></d:Probe></e:Body></e:Envelope>";
}

std::string buildGetSystemDateAndTimeEnvelope() {
    return wrapBody("", "<GetSystemDateAndTime xmlns=\"http://www.onvif.org/ver10/device/wsdl\"/>");
}

std::string buildGetCapabilitiesEnvelope() {
    return wrapBody("", "<GetCapabilities xmlns=\"http://www.onvif.org/ver10/device/wsdl\"><Category>Media</Category></GetCapabilities>");
}

std::string buildGetProfilesEnvelope(const UsernameToken &token) {
    return wrapBody(buildSecurityHeader(token), "<GetProfiles xmlns=\"http://www.onvif.org/ver10/media/wsdl\"/>");
}

std::string buildGetStreamUriEnvelope(const UsernameToken &token, const std::string &profileToken) {
    // Stream=RTP-Unicast + Protocol=RTSP：要“RTSP 控制、RTP 单播”的地址
    return wrapBody(buildSecurityHeader(token),
                    "<GetStreamUri xmlns=\"http://www.onvif.org/ver10/media/wsdl\"><StreamSetup>"
                    "<Stream xmlns=\"http://www.onvif.org/ver10/schema\">RTP-Unicast</Stream>"
                    "<Transport xmlns=\"http://www.onvif.org/ver10/schema\"><Protocol>RTSP</Protocol></Transport>"
                    "</StreamSetup><ProfileToken>" + profileToken + "</ProfileToken></GetStreamUri>");
}

bool parseProbeMatch(const std::string &responseXml, DiscoveredDevice &parsedDevice) {
    XmlQuery query(responseXml);
    if (!query.isValid() || query.findNodes("//" + element("ProbeMatch")).empty()) {
        return false;
    }
    parsedDevice.endpointAddress = query.findText("//" + element("EndpointReference") + "/" + element("Address"));
    parsedDevice.scopes = query.findText("//" + element("ProbeMatch") + "/" + element("Scopes"));
    parsedDevice.relatesTo = query.findText("//" + element("RelatesTo"));
    // XAddrs 可能有好几个地址（空格分开，例如 IPv4 + IPv6）：取第一个 http://
    const std::string addressList = query.findText("//" + element("ProbeMatch") + "/" + element("XAddrs"));
    size_t position = 0;
    while (position < addressList.size()) {
        const size_t end = addressList.find(' ', position);
        const std::string address = addressList.substr(position, end == std::string::npos ? std::string::npos : end - position);
        if (address.rfind("http://", 0) == 0) {
            parsedDevice.deviceServiceUrl = address;
            break;
        }
        position = end == std::string::npos ? addressList.size() : end + 1;
    }
    return !parsedDevice.deviceServiceUrl.empty();
}

bool parseSystemDateAndTime(const std::string &responseXml, int64_t &deviceUnixTimeSeconds) {
    XmlQuery query(responseXml);
    const std::string utcPath = "//" + element("UTCDateTime");
    const std::string yearText = query.findText(utcPath + "/" + element("Date") + "/" + element("Year"));
    if (yearText.empty()) {
        return false;
    }
    auto readNumber = [&](const char *parentName, const char *fieldName) {
        return std::atoi(query.findText(utcPath + "/" + element(parentName) + "/" + element(fieldName)).c_str());
    };
    deviceUnixTimeSeconds = makeUnixTimeFromUtc(std::atoi(yearText.c_str()), readNumber("Date", "Month"),
                                                      readNumber("Date", "Day"), readNumber("Time", "Hour"),
                                                      readNumber("Time", "Minute"), readNumber("Time", "Second"));
    return true;
}

bool parseMediaServiceUrl(const std::string &responseXml, std::string &mediaServiceUrl) {
    XmlQuery query(responseXml);
    mediaServiceUrl = query.findText("//" + element("Capabilities") + "/" + element("Media") + "/" + element("XAddr"));
    return !mediaServiceUrl.empty();
}

bool parseProfiles(const std::string &responseXml, std::vector<MediaProfile> &profiles) {
    XmlQuery query(responseXml);
    profiles.clear();
    for (xmlNode *profileNode : query.findNodes("//" + element("GetProfilesResponse") + "/" + element("Profiles"))) {
        MediaProfile profile;
        profile.profileToken = XmlQuery::getAttribute(profileNode, "token");
        profile.profileName = query.findText(element("Name"), profileNode);
        const std::string encoderPath = element("VideoEncoderConfiguration");
        profile.encodingName = query.findText(encoderPath + "/" + element("Encoding"), profileNode);
        profile.width = std::atoi(query.findText(encoderPath + "/" + element("Resolution") + "/" + element("Width"), profileNode).c_str());
        profile.height = std::atoi(query.findText(encoderPath + "/" + element("Resolution") + "/" + element("Height"), profileNode).c_str());
        if (!profile.profileToken.empty()) {
            profiles.push_back(profile);
        }
    }
    return !profiles.empty();
}

bool parseStreamUri(const std::string &responseXml, std::string &rtspUrl) {
    XmlQuery query(responseXml);
    rtspUrl = query.findText("//" + element("MediaUri") + "/" + element("Uri"));
    return rtspUrl.rfind("rtsp://", 0) == 0;
}

std::string parseSoapFaultSubcode(const std::string &responseXml) {
    XmlQuery query(responseXml);
    if (query.findNodes("//" + element("Fault")).empty()) {
        return "";
    }
    const std::string subcode = query.findText("//" + element("Fault") + "//" + element("Subcode") + "/" + element("Value"));
    return subcode.empty() ? "（Fault，没有 Subcode）" : subcode;
}
