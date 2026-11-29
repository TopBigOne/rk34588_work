#pragma once

#include <string>
#include <vector>

// M2：把 H.264 发给浏览器。参数（argv 里 "m2" 后面的部分）：
//   camera                    板子摄像头 + MPP 编码（只有板子上有）
//   file <路径>               H.264 裸流文件，按 30 fps 循环（Mac 上测试、或者没摄像头时用）
//   --no-pli-idr              收到 PLI 不出 IDR（对比首帧要等多久）
//   --baseline                编码器用 Baseline profile（默认 High），看浏览器协商结果
//   --bps <N> --gop <N> --rotation <0..3>   摄像头编码参数
//   --seconds <N>             跑 N 秒退出（0 = 到 Ctrl+C）
int runM2SendVideo(const std::vector<std::string> &arguments);
