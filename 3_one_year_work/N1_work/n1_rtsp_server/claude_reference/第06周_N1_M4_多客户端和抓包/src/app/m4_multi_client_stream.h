#pragma once

#include "app/command_line.h"

/**
 * @brief M4 入口：多客户端共享一路源（文件或摄像头），每个连接一个会话线程 + 一个发送线程
 * @param[in] options 命令行（源类型、文件、--loop、--port、故障注入开关）
 * @return 1 = 启动失败；成功时一直 accept，Ctrl+C 结束
 */
int runM4MultiClientStream(const CommandLineOptions &options);
