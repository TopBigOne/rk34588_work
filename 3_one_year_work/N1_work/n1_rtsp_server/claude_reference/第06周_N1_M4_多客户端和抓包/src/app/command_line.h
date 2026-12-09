#pragma once

#include <cstdint>
#include <string>

#include "common/fault_injection_config.h"

// 命令行：n1_rtsp_server <里程碑> [源类型] [文件路径或编码格式] [开关...]
//   m1 [文件]  |  m2 [文件]  |  m3/m4 file [文件]  |  m3/m4 camera [h264|h265]
// 开关（可以放在任何位置）：
//   --loop  --port N  --drop-every N  --initial-seq N  --timestamp-jump-at N
//   --corrupt-sdp-sps  --omit-fu-end-bit  --close-after-half-response
struct CommandLineOptions {
    std::string milestoneName = "m4";
    std::string sourceType = "file";  // "file" / "camera"
    std::string filePath;             // 空 = 用 app_config.h 里的默认文件
    std::string cameraCodecName = "h264";
    bool shouldLoop = false;
    uint16_t port = 8554;
    FaultInjectionConfig faultInjection;
};

/**
 * @brief 解析命令行
 * @param[in]  argc          同 main
 * @param[in]  argv          同 main
 * @param[out] outputOptions 解析结果；没给的保持默认值
 * @return true = 成功；false = 有不认识的开关或开关缺数字（已打印用法）
 */
bool parseCommandLine(int argc, char **argv, CommandLineOptions &outputOptions);

/**
 * @brief 把打开了的故障注入开关打印出来（一个都没开时打印“故障注入：无”）
 */
void printFaultInjectionConfig(const FaultInjectionConfig &faultInjection);
