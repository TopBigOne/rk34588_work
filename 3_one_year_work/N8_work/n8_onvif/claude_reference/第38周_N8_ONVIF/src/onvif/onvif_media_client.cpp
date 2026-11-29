#include "onvif/onvif_media_client.h"

#include <utility>

#include "common/log.h"
#include "common/time_utils.h"
#include "onvif/ws_discovery_client.h"

static const char *kTag = "OnvifMedia";
static const char *kSoapContentType = "application/soap+xml; charset=utf-8";

OnvifMediaClient::OnvifMediaClient(HttpPostClient &requestedHttpClient, std::string requestedDeviceServiceUrl)
    : httpClient(requestedHttpClient), deviceServiceUrl(std::move(requestedDeviceServiceUrl)) {}

bool OnvifMediaClient::postSoap(const std::string &serviceUrl, const std::string &envelope, const char *actionName,
                                std::string &responseXml) {
    isLastFailureAuthorization = false;
    const int statusCode = httpClient.post(serviceUrl, kSoapContentType, envelope, responseXml);
    if (statusCode == 200) {
        return true;
    }
    if (statusCode < 0) {
        LOGE(kTag, "%s：网络失败（设备断电？地址不对？）", actionName);
        return false;
    }
    // SOAP 出错时 HTTP 一般是 400 或 500，正文是 Fault；有的设备鉴权失败直接回 HTTP 401
    const std::string faultSubcode = parseSoapFaultSubcode(responseXml);
    isLastFailureAuthorization = statusCode == 401 || faultSubcode.find("NotAuthorized") != std::string::npos;
    LOGE(kTag, "%s：HTTP %d，SOAP Fault %s%s", actionName, statusCode, faultSubcode.empty() ? "（无）" : faultSubcode.c_str(),
         isLastFailureAuthorization ? " → 鉴权失败（用户名、密码，或者 Created 和设备时钟差太多）" : "");
    return false;
}

bool OnvifMediaClient::fetchDeviceClockOffset(int64_t &clockOffsetSeconds) {
    std::string responseXml;
    int64_t deviceUnixTimeSeconds = 0;
    if (!postSoap(deviceServiceUrl, buildGetSystemDateAndTimeEnvelope(), "GetSystemDateAndTime", responseXml) ||
        !parseSystemDateAndTime(responseXml, deviceUnixTimeSeconds)) {
        return false;
    }
    clockOffsetSeconds = deviceUnixTimeSeconds - getUnixTimeSeconds();
    LOGI(kTag, "设备时间 %s，和本机差 %lld 秒", formatUtcTime(deviceUnixTimeSeconds).c_str(),
         static_cast<long long>(clockOffsetSeconds));
    return true;
}

bool OnvifMediaClient::fetchMediaServiceUrl(std::string &mediaServiceUrl) {
    std::string responseXml;
    if (!postSoap(deviceServiceUrl, buildGetCapabilitiesEnvelope(), "GetCapabilities", responseXml)) {
        return false;
    }
    if (!parseMediaServiceUrl(responseXml, mediaServiceUrl)) {
        LOGE(kTag, "GetCapabilities 里没有 Media 服务地址（只支持 Media2 的新设备？）");
        return false;
    }
    LOGI(kTag, "Media 服务：%s", mediaServiceUrl.c_str());
    return true;
}

bool OnvifMediaClient::fetchProfiles(const std::string &mediaServiceUrl, const UsernameToken &token,
                                     std::vector<MediaProfile> &profiles) {
    std::string responseXml;
    if (!postSoap(mediaServiceUrl, buildGetProfilesEnvelope(token), "GetProfiles", responseXml)) {
        return false;
    }
    if (!parseProfiles(responseXml, profiles)) {
        LOGE(kTag, "GetProfiles 响应里没有 Profiles");
        return false;
    }
    return true;
}

bool OnvifMediaClient::fetchStreamUri(const std::string &mediaServiceUrl, const UsernameToken &token, MediaProfile &profile) {
    std::string responseXml;
    if (!postSoap(mediaServiceUrl, buildGetStreamUriEnvelope(token, profile.profileToken), "GetStreamUri", responseXml)) {
        return false;
    }
    if (!parseStreamUri(responseXml, profile.rtspUrl)) {
        LOGE(kTag, "GetStreamUri 响应里没有 rtsp:// 地址");
        return false;
    }
    return true;
}

std::vector<DiscoveredStream> discoverAllStreamUris(const std::string &userName, const std::string &password, int probeWaitMs,
                                                    const std::string &probeTargetAddress, int64_t clockSkewSeconds) {
    std::vector<DiscoveredStream> streams;
    WsDiscoveryClient discoveryClient;
    if (!discoveryClient.openSocket("") || !discoveryClient.sendProbe(probeTargetAddress)) {
        return streams;
    }
    const std::vector<DiscoveredDevice> devices = discoveryClient.receiveProbeMatches(probeWaitMs);
    LOGI(kTag, "发现 %zu 台设备", devices.size());
    HttpPostClient httpClient(5000);
    for (const DiscoveredDevice &device : devices) {
        LOGI(kTag, "== %s（%s）", device.ipAddress.c_str(), device.deviceServiceUrl.c_str());
        OnvifMediaClient mediaClient(httpClient, device.deviceServiceUrl);
        int64_t clockOffsetSeconds = 0;
        std::string mediaServiceUrl;
        std::vector<MediaProfile> profiles;
        if (!mediaClient.fetchDeviceClockOffset(clockOffsetSeconds) || !mediaClient.fetchMediaServiceUrl(mediaServiceUrl)) {
            continue;
        }
        // 每个请求一个新的 UsernameToken（nonce 不能重复用）
        if (!mediaClient.fetchProfiles(mediaServiceUrl,
                                       makeUsernameToken(userName, password, clockOffsetSeconds + clockSkewSeconds), profiles)) {
            continue;
        }
        for (MediaProfile &profile : profiles) {
            if (mediaClient.fetchStreamUri(mediaServiceUrl,
                                           makeUsernameToken(userName, password, clockOffsetSeconds + clockSkewSeconds), profile)) {
                streams.push_back({device, profile});
            }
        }
    }
    return streams;
}

std::string makeRtspUrlWithCredentials(const std::string &rtspUrl, const std::string &userName, const std::string &password) {
    const std::string kScheme = "rtsp://";
    if (rtspUrl.rfind(kScheme, 0) != 0 || rtspUrl.find('@') != std::string::npos) {
        return rtspUrl; // 不是 rtsp:// 或者已经带了账号
    }
    // 用户名密码里有 @ : / 这类字符时要做 URL 编码（这里没做，推断常见 IPC 账号不含这些字符）
    return kScheme + userName + ":" + password + "@" + rtspUrl.substr(kScheme.size());
}
