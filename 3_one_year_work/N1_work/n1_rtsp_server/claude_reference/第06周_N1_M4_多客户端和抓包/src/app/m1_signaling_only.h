#pragma once

/**
 * @brief M1 入口：监听 8554，一次服务一个客户端，只走 RTSP 信令（PLAY 后不发数据）
 * @param[in] filePath H.264 Annex B 文件路径；只读开头找 SPS/PPS 生成 SDP，文件名就是 URL 里的流名字
 * @return 1 = 启动失败（文件读不了、找不到 SPS/PPS、端口监听失败）；成功时一直 accept，Ctrl+C 结束
 * @note 连接断开后回去 accept，可以反复连
 */
int runM1SignalingOnly(const char *filePath);
