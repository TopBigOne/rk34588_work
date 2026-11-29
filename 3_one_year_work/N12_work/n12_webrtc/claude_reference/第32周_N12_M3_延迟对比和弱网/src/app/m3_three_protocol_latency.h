#pragma once

#include <string>
#include <vector>

// M3：同一路编码同时出 WebRTC 和 RTMP（RTMP 推到 Mac 上的 SRS，SRS 再转出 RTSP），三个窗口同屏测延迟。参数：
//   camera | file <路径>        码流来源（同 M2）
//   --rtmp-url <URL>           例 rtmp://192.168.1.10:1935/live/cam（脚本运行时取 Mac 的 IP）；不给就只出 WebRTC
//   --drop-percent <P>         WebRTC 发送端随机丢 P% 的 RTP 包（弱网实验）
//   --no-pli-idr、--baseline、--bps、--gop、--rotation、--seconds   同 M2
int runM3ThreeProtocolLatency(const std::vector<std::string> &arguments);
