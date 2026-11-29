#pragma once

#include <string>

// 按 rate 倍速播 recordingSeconds 秒录像（不开界面），打印解码 / 送显 / 丢弃 / 耗时。
// shouldConvertByRga：回调里用 RGA 转 RGBX（模拟界面的开销）；shouldUseImmediateOutput：MPP_DEC_SET_IMMEDIATE_OUT
int runM3TrickPlay(const std::string &databaseFilePath, int channelIndex, const char *startTimeText, double rate,
                   int recordingSeconds, bool shouldConvertByRga, bool shouldUseImmediateOutput);
