// 经 /dev/i2c-N 读 sensor 寄存器（IMX415：16 位寄存器地址，8 位值）。和 i2ctransfer -f -y 3 w2@0x1a 0x31 0x1a r1 做的事一样。
// 只读不写：写寄存器会和驱动、3A 抢着改 sensor 状态
#pragma once

#include <cstdint>

class SensorRegisterReader {
public:
    SensorRegisterReader() = default;
    ~SensorRegisterReader();
    SensorRegisterReader(const SensorRegisterReader &) = delete;
    SensorRegisterReader &operator=(const SensorRegisterReader &) = delete;

    bool openBus(int requestedBusIndex); // 打开 /dev/i2c-<requestedBusIndex>
    // 一次 I2C_RDWR 发两条消息：① 写 2 字节寄存器地址（高字节在前）② 读 1 字节。true = 成功
    bool readRegister8(uint16_t deviceAddress, uint16_t registerAddress, uint8_t &registerValue);

private:
    int busFd = -1;
};
