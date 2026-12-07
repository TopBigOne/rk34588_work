#pragma once

#include <string>

/**
 * @brief 只编主码流写文件：摄像头 → MPP（rotation = kRotation）→ H.264 裸流文件。用来单独核对旋转方向
 * @param[in] frameCount  要编多少帧（不含开头丢掉的 kSkipFrameCount 帧），例如 90
 * @param[in] outputPath  输出文件路径，例如 "/userdata/av/cam_main.h264"
 * @return 0 = 编满 frameCount 帧；1 = 打不开摄像头、编码器或文件，或者中途失败（已打印原因）
 * @note 摄像头被别的进程（比如 GStreamer）占着时会失败，先 pkill gst-launch
 */
int runMainStreamToFile(int frameCount, const std::string &outputPath);
