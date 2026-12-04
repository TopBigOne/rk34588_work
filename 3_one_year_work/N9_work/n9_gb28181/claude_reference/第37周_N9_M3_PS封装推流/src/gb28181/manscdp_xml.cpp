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

std::string buildCatalogResponseXml(const GbDeviceConfig &config, const std::string &querySn) {
    return std::string(kXmlDeclaration) +
           "<Response>\r\n"
           "<CmdType>Catalog</CmdType>\r\n"
           "<SN>" + querySn + "</SN>\r\n"
           "<DeviceID>" + config.deviceId + "</DeviceID>\r\n"
           "<SumNum>1</SumNum>\r\n"
           "<DeviceList Num=\"1\">\r\n"
           "<Item>\r\n"
           "<DeviceID>" + config.channelId + "</DeviceID>\r\n"
           "<Name>" + config.channelName + "</Name>\r\n"
           "<Manufacturer>" + config.manufacturer + "</Manufacturer>\r\n"
           "<Model>" + config.model + "</Model>\r\n"
           "<Owner>Owner</Owner>\r\n"
           "<CivilCode>" + config.platformDomain.substr(0, 6) + "</CivilCode>\r\n" // 行政区划：编码前 6 位（推断）
           "<Address>Address</Address>\r\n"
           "<Parental>0</Parental>\r\n"                   // 0 = 没有子设备
           "<ParentID>" + config.deviceId + "</ParentID>\r\n"
           "<SafetyWay>0</SafetyWay>\r\n"
           "<RegisterWay>1</RegisterWay>\r\n"             // 1 = 按 Digest 注册
           "<Secrecy>0</Secrecy>\r\n"
           "<Status>ON</Status>\r\n"
           "</Item>\r\n"
           "</DeviceList>\r\n"
           "</Response>\r\n";
}

std::string buildDeviceInfoResponseXml(const GbDeviceConfig &config, const std::string &querySn) {
    return std::string(kXmlDeclaration) +
           "<Response>\r\n"
           "<CmdType>DeviceInfo</CmdType>\r\n"
           "<SN>" + querySn + "</SN>\r\n"
           "<DeviceID>" + config.deviceId + "</DeviceID>\r\n"
           "<DeviceName>" + config.deviceName + "</DeviceName>\r\n"
           "<Result>OK</Result>\r\n"
           "<Manufacturer>" + config.manufacturer + "</Manufacturer>\r\n"
           "<Model>" + config.model + "</Model>\r\n"
           "<Firmware>" + config.firmware + "</Firmware>\r\n"
           "<Channel>1</Channel>\r\n"
           "</Response>\r\n";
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
