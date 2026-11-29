#pragma once

#include <cstdint>
#include <string>

// Qt 界面。startTimeMs < 0 时从第一段开头播。
// 环境变量：N4_UI_DEMO=1 按固定顺序点一遍；N4_SCREENSHOT_PATH=xxx.png 每 N4_SCREENSHOT_INTERVAL_MS（默认 3000）截一张图，
// 文件名后面加序号（上板自测用：截图拉回 Mac 看）
int runM4PlaybackUi(int argc, char **argv, const std::string &databaseFilePath, int channelIndex, int64_t startTimeMs);
