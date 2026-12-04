#pragma once

#include <string>

// capture：从 videoPath（脚本 find_video_node.sh 按名字查到的 ISP mainpath）采 frameCount 帧，MPP 编成 H.264 写到 outputPath。
// requestedWidth / requestedHeight 是向驱动要的分辨率，驱动可能改（故障注入 ③ 用来看这一点）
int runM2CaptureEncode(const std::string &videoPath, int frameCount, const std::string &outputPath, int requestedWidth,
                       int requestedHeight);
