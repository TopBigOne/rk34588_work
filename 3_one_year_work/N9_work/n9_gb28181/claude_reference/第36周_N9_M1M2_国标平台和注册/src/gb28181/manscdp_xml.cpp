#include "gb28181/manscdp_xml.h"

#include "common/text_utils.h"

// 国标规定 XML 用 GB2312；我们发的内容全是 ASCII，GB2312 和 UTF-8 编出来字节一样
static const char *const kXmlDeclaration = "<?xml version=\"1.0\" encoding=\"GB2312\"?>\r\n";

std::string buildKeepaliveXml(const GbDeviceConfig &config, int sn) {
    return std::string(kXmlDeclaration) +
           "<Notify>\r\n"
           "<CmdType>Keepalive</CmdType>\r\n"
           "<SN>" +
           std::to_string(sn) +
           "</SN>\r\n"
           "<DeviceID>" +
           config.deviceId +
           "</DeviceID>\r\n"
           "<Status>OK</Status>\r\n"
           "</Notify>\r\n";
}

std::string getXmlElementText(const std::string &xmlText, const std::string &tagName) {
    const std::string openTag = "<" + tagName + ">";
    const std::string closeTag = "</" + tagName + ">";
    const size_t openIndex = xmlText.find(openTag);
    if (openIndex == std::string::npos) {
        return {};
    }
    const size_t textBegin = openIndex + openTag.size();
    const size_t closeIndex = xmlText.find(closeTag, textBegin);
    if (closeIndex == std::string::npos) {
        return {};
    }
    return trimSpaces(xmlText.substr(textBegin, closeIndex - textBegin));
}
