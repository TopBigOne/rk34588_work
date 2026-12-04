#include "sensor/sensor_register_reader.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/i2c-dev.h> // I2C_RDWR
#include <linux/i2c.h>     // struct i2c_msg、I2C_M_RD
#include <sys/ioctl.h>
#include <unistd.h>

#include "common/log.h"

static const char *kTag = "SensorRegister";

SensorRegisterReader::~SensorRegisterReader() {
    if (busFd >= 0) {
        close(busFd);
    }
}

bool SensorRegisterReader::openBus(int requestedBusIndex) {
    char busPath[32];
    std::snprintf(busPath, sizeof(busPath), "/dev/i2c-%d", requestedBusIndex);
    busFd = open(busPath, O_RDWR | O_CLOEXEC);
    if (busFd < 0) {
        LOGE(kTag, "open %s：%s", busPath, strerror(errno));
        return false;
    }
    return true;
}

bool SensorRegisterReader::readRegister8(uint16_t deviceAddress, uint16_t registerAddress, uint8_t &registerValue) {
    // 寄存器地址 16 位，大端发出去：0x311A → 0x31、0x1A
    uint8_t registerAddressBytes[2] = {static_cast<uint8_t>(registerAddress >> 8),
                                       static_cast<uint8_t>(registerAddress & 0xFF)};
    i2c_msg messages[2] = {};
    // 第 1 条：写。addr 是 7 位从地址（0x1a），flags = 0 表示写
    messages[0].addr = deviceAddress;
    messages[0].flags = 0;
    messages[0].len = sizeof(registerAddressBytes);
    messages[0].buf = registerAddressBytes;
    // 第 2 条：读 1 字节。两条消息之间是“重复起始”（repeated start），中间不发停止位，sensor 才知道读的是刚才那个地址
    messages[1].addr = deviceAddress;
    messages[1].flags = I2C_M_RD;
    messages[1].len = 1;
    messages[1].buf = &registerValue;

    i2c_rdwr_ioctl_data transfer = {};
    transfer.msgs = messages;
    transfer.nmsgs = 2;
    // I2C_RDWR 不检查“这个从地址已经被驱动占用”（I2C_SLAVE 才检查），所以驱动绑着 sensor 也能读，效果同 i2ctransfer -f
    if (ioctl(busFd, I2C_RDWR, &transfer) != 2) {
        LOGE(kTag, "I2C_RDWR 读 0x%02x 的寄存器 0x%04x 失败：%s", deviceAddress, registerAddress, strerror(errno));
        return false;
    }
    return true;
}
