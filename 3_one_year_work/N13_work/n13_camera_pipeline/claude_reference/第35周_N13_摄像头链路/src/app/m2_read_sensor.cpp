#include "app/m2_read_sensor.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "app/app_config.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "sensor/sensor_register_reader.h"

static const char *kTag = "M2";

namespace {

// 读一个 V4L2 控件的当前值（sensor 子设备上的 exposure、analogue_gain），读不到返回 false
bool readSubdevControl(int subdevFd, uint32_t controlId, int32_t &controlValue) {
    v4l2_control control = {};
    control.id = controlId;
    if (ioctl(subdevFd, VIDIOC_G_CTRL, &control) != 0) {
        return false;
    }
    controlValue = control.value;
    return true;
}

} // namespace

int runM2ReadChipId() {
    LOGI(kTag, "===== 读 sensor chip ID（/dev/i2c-%d，从地址 0x%02x，寄存器 0x%04X）=====", kSensorI2cBusIndex,
         kSensorI2cAddress, kChipIdRegister);
    SensorRegisterReader reader;
    uint8_t chipId = 0;
    if (!reader.openBus(kSensorI2cBusIndex) || !reader.readRegister8(kSensorI2cAddress, kChipIdRegister, chipId)) {
        return 1;
    }
    const bool isMatched = chipId == kExpectedChipId;
    LOGI(kTag, "chip id = 0x%02X，驱动里的 CHIP_ID = 0x%02X：%s", chipId, kExpectedChipId, isMatched ? "一致" : "不一致");
    return isMatched ? 0 : 1;
}

int runM2WatchSensorRegisters(const std::string &sensorSubdevPath, int sampleCount) {
    LOGI(kTag, "===== 看 3A 写进 sensor 的曝光和增益（%s，%d 次）=====", sensorSubdevPath.c_str(), sampleCount);
    SensorRegisterReader reader;
    if (!reader.openBus(kSensorI2cBusIndex)) {
        return 1;
    }
    const int subdevFd = open(sensorSubdevPath.c_str(), O_RDWR | O_CLOEXEC);
    if (subdevFd < 0) {
        LOGE(kTag, "open %s：%s", sensorSubdevPath.c_str(), strerror(errno));
        return 1;
    }
    for (int sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex) {
        uint8_t gainLow = 0, gainHigh = 0, shutterLow = 0, shutterMiddle = 0, shutterHigh = 0;
        const bool isRegisterRead = reader.readRegister8(kSensorI2cAddress, kGainRegisterLow, gainLow) &&
                                    reader.readRegister8(kSensorI2cAddress, kGainRegisterHigh, gainHigh) &&
                                    reader.readRegister8(kSensorI2cAddress, kShutterRegisterLow, shutterLow) &&
                                    reader.readRegister8(kSensorI2cAddress, kShutterRegisterMiddle, shutterMiddle) &&
                                    reader.readRegister8(kSensorI2cAddress, kShutterRegisterHigh, shutterHigh);
        int32_t exposureLines = -1, analogueGain = -1;
        const bool isControlRead = readSubdevControl(subdevFd, V4L2_CID_EXPOSURE, exposureLines) &&
                                   readSubdevControl(subdevFd, V4L2_CID_ANALOGUE_GAIN, analogueGain);
        if (!isRegisterRead) {
            close(subdevFd);
            return 1;
        }
        const int gainRegister = (gainHigh & 0x07) << 8 | gainLow;
        const int shutterRegister = (shutterHigh & 0x0F) << 16 | shutterMiddle << 8 | shutterLow;
        if (isControlRead) {
            LOGI(kTag, "寄存器：增益 0x%03x，SHR0 %d | 控件：analogue_gain 0x%03x，exposure %d 行 | SHR0 + exposure = %d（= VTS）",
                 gainRegister, shutterRegister, analogueGain, exposureLines, shutterRegister + exposureLines);
        } else {
            LOGI(kTag, "寄存器：增益 0x%03x，SHR0 %d | 控件读不到：%s", gainRegister, shutterRegister, strerror(errno));
        }
        sleepForUs(500 * 1000);
    }
    close(subdevFd);
    return 0;
}
