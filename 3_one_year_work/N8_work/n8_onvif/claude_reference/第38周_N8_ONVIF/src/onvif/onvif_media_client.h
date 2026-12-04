// 对一台设备走完拿 RTSP 地址的四步（都是 HTTP POST，Content-Type: application/soap+xml）：
// ① GetSystemDateAndTime（不鉴权）→ 设备时钟和本机的差 ② GetCapabilities → Media 服务地址
// ③ GetProfiles（带 UsernameToken）→ 每个码流 ④ 每个码流 GetStreamUri（带 UsernameToken）→ rtsp:// 地址
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "net/http_post_client.h"
#include "onvif/onvif_xml.h"

class OnvifMediaClient {
public:
    OnvifMediaClient(HttpPostClient &requestedHttpClient, std::string requestedDeviceServiceUrl);

    bool fetchDeviceClockOffset(int64_t &clockOffsetSeconds); // 设备时间 − 本机时间
    bool fetchMediaServiceUrl(std::string &mediaServiceUrl);
    bool fetchProfiles(const std::string &mediaServiceUrl, const UsernameToken &token, std::vector<MediaProfile> &profiles);
    bool fetchStreamUri(const std::string &mediaServiceUrl, const UsernameToken &token, MediaProfile &profile);
    // 最近一次失败是不是鉴权失败（HTTP 401，或 SOAP Fault 的 Subcode 是 NotAuthorized）
    bool wasLastFailureAuthorization() const { return isLastFailureAuthorization; }

private:
    bool postSoap(const std::string &serviceUrl, const std::string &envelope, const char *actionName, std::string &responseXml);

    HttpPostClient &httpClient;
    const std::string deviceServiceUrl;
    bool isLastFailureAuthorization = false;
};

struct DiscoveredStream {
    DiscoveredDevice device;
    MediaProfile profile;
};

// 一步到位：发现局域网里所有 IPC，拿到每个码流的 RTSP 地址（NVR 启动时调用）。
// probeTargetAddress 空串 = 组播；clockSkewSeconds 是故障注入用的（Created 故意偏这么多秒），正常传 0
std::vector<DiscoveredStream> discoverAllStreamUris(const std::string &userName, const std::string &password, int probeWaitMs,
                                                    const std::string &probeTargetAddress, int64_t clockSkewSeconds);

// rtsp://IP:554/xxx → rtsp://用户:密码@IP:554/xxx（GetStreamUri 返回的地址不带账号，拉流时 RTSP 自己再鉴权一次）
std::string makeRtspUrlWithCredentials(const std::string &rtspUrl, const std::string &userName, const std::string &password);
