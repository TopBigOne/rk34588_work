#pragma once

#include <string>

// chipid：读 0x311A，和驱动的 CHIP_ID 比。返回 0 = 一致
int runM2ReadChipId();
// sensorregs：每 500 ms 读一次 sensor 的增益、快门寄存器，同时读子设备的 exposure / analogue_gain 控件，读 sampleCount 次。
// 3A 在跑、画面在出流时能看到数字跟着光线变；驱动里 SHR0 = 当前 VTS − exposure，所以两者之和应该不变
int runM2WatchSensorRegisters(const std::string &sensorSubdevPath, int sampleCount);
