#pragma once

#include <string>

// M1：只连通不发媒体。signalingMode = "stdin"（复制粘贴）或 "ws"（网页经 WebSocket 自动交换）。
// 连上后保持 keepSeconds 秒（0 = 一直到 Ctrl+C），期间 DataChannel 回应网页的 ping
int runM1ConnectOnly(const std::string &signalingMode, int keepSeconds);
