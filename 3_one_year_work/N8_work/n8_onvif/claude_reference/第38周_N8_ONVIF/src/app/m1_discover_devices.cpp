#include "app/m1_discover_devices.h"

#include "common/log.h"
#include "onvif/ws_discovery_client.h"

static const char *kTag = "M1";

int runM1DiscoverDevices(const std::string &probeTargetAddress, int probeWaitMs) {
    LOGI(kTag, "===== M1：WS-Discovery（%s，等 %d ms）=====",
         probeTargetAddress.empty() ? "组播 239.255.255.250:3702" : probeTargetAddress.c_str(), probeWaitMs);
    WsDiscoveryClient discoveryClient;
    if (!discoveryClient.openSocket("") || !discoveryClient.sendProbe(probeTargetAddress)) {
        return 1;
    }
    const std::vector<DiscoveredDevice> devices = discoveryClient.receiveProbeMatches(probeWaitMs);
    LOGI(kTag, "发现 %zu 台设备", devices.size());
    for (const DiscoveredDevice &device : devices) {
        LOGI(kTag, "  IP %s | %s | XAddrs %s", device.ipAddress.c_str(), device.endpointAddress.c_str(),
             device.deviceServiceUrl.c_str());
        LOGI(kTag, "    Scopes：%s", device.scopes.c_str());
    }
    return 0; // 0 台也不算错：局域网里本来就可能没有摄像头
}
