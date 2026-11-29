#pragma once

#include <string>

#include "gb28181/gb_device_config.h"

inline constexpr const char *kManscdpContentType = "Application/MANSCDP+xml";

std::string buildKeepaliveXml(const GbDeviceConfig &config, int sn);

// 回平台的 Catalog 查询：1 个通道（SumNum=1），SN 和查询里的一样
std::string buildCatalogResponseXml(const GbDeviceConfig &config, const std::string &querySn);

// 回平台的 DeviceInfo 查询
std::string buildDeviceInfoResponseXml(const GbDeviceConfig &config, const std::string &querySn);

// 简单取 <tagName>文字</tagName> 的文字；不处理嵌套同名标签和属性，平台发来的查询够用
std::string getXmlElementText(const std::string &xmlText, const std::string &tagName);
