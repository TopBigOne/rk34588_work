// ONVIF 用到的报文模板和响应解析。模板就是固定的几段 XML（手写比 gSOAP 生成的代码好讲）；
// 解析用 libxml2 + XPath 的 local-name()：不管设备用的命名空间前缀是 tt: 还是 ns2:，只认元素名。
// 报文格式按 ONVIF Core / Media 规范和 WS-Discovery 2005/04 的常见写法（推断：没有真 IPC 抓包对照）
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "onvif/ws_security_token.h"

struct DiscoveredDevice {
    std::string endpointAddress;  // EndpointReference/Address，例 urn:uuid:...（去重用）
    std::string deviceServiceUrl; // XAddrs 里第一个 http 地址
    std::string ipAddress;        // ProbeMatch 从哪个 IP 回来的
    std::string scopes;           // 空格分开的 onvif://www.onvif.org/name/... 等
    std::string relatesTo;        // 回的是哪个 Probe（Probe 的 MessageID）
};

struct MediaProfile {
    std::string profileToken;
    std::string profileName;
    std::string encodingName; // H264 / H265 / JPEG
    int width = 0;
    int height = 0;
    std::string rtspUrl;
};

// ===== 请求 =====
std::string buildProbeEnvelope(const std::string &messageUuid);
std::string buildGetSystemDateAndTimeEnvelope();
std::string buildGetCapabilitiesEnvelope();
std::string buildGetProfilesEnvelope(const UsernameToken &token);
std::string buildGetStreamUriEnvelope(const UsernameToken &token, const std::string &profileToken);

// ===== 响应 =====
bool parseProbeMatch(const std::string &responseXml, DiscoveredDevice &parsedDevice);
bool parseSystemDateAndTime(const std::string &responseXml, int64_t &deviceUnixTimeSeconds); // 取 UTCDateTime
bool parseMediaServiceUrl(const std::string &responseXml, std::string &mediaServiceUrl);
bool parseProfiles(const std::string &responseXml, std::vector<MediaProfile> &profiles);
bool parseStreamUri(const std::string &responseXml, std::string &rtspUrl);
// SOAP Fault 的 Subcode 值（例 "ter:NotAuthorized"）；不是 Fault 返回空串
std::string parseSoapFaultSubcode(const std::string &responseXml);
