#pragma once

#include <string>

// M1：发 Probe，打印每台设备的 IP、EndpointReference、XAddrs、Scopes。probeTargetAddress 空串 = 组播
int runM1DiscoverDevices(const std::string &probeTargetAddress, int probeWaitMs);
