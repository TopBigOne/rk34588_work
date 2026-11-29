#pragma once

#include <cstdint>

// IMX415 在 CSI3 那个口：设备树 rk3588-alientek-cameras.dtsi 第 19 行 &i2c3 下的 imx415@1a；
// 开机日志 “imx415 3-001a: Detected imx415 id 0000e0”（2026-11-29 板子实测）
inline constexpr int kSensorI2cBusIndex = 3;
inline constexpr uint16_t kSensorI2cAddress = 0x1a;
// 驱动 kernel/drivers/media/i2c/imx415.c 第 81～82 行
inline constexpr uint16_t kChipIdRegister = 0x311A;
inline constexpr uint8_t kExpectedChipId = 0xE0;
// 同一个驱动第 88～99 行：长帧（非 HDR 时就是唯一一帧）的增益、快门寄存器
inline constexpr uint16_t kGainRegisterLow = 0x3090;
inline constexpr uint16_t kGainRegisterHigh = 0x3091;
inline constexpr uint16_t kShutterRegisterLow = 0x3050; // SHR0，20 位：0x3050 低 8 位、0x3051 中 8 位、0x3052 高 4 位
inline constexpr uint16_t kShutterRegisterMiddle = 0x3051;
inline constexpr uint16_t kShutterRegisterHigh = 0x3052;
// sensor 子设备节点：media-ctl -d /dev/media1 -p 里 m00_b_imx415 3-001a 那个实体（实测 /dev/v4l-subdev2；会变，用脚本查）
inline constexpr const char *kDefaultSensorSubdevPath = "/dev/v4l-subdev2";
