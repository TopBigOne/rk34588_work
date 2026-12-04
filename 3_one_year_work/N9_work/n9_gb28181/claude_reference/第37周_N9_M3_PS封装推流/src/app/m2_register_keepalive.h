#pragma once

#include "gb28181/gb_device_config.h"

// 注册 + 心跳，Ctrl+C 退出时注销。返回 0 = 正常退出，1 = 启动失败或鉴权失败
int runM2RegisterKeepalive(const GbDeviceConfig &config);
