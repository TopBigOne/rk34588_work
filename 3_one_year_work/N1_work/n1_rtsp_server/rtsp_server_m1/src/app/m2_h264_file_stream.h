#pragma once

/**
 * @brief M2 入口：H.264 文件 → 按帧分组 → PLAY 后按 30 fps 打成 RTP，interleaved 发给客户端
 * @param[in] filePath H.264 Annex B 文件路径（整个读进内存）；文件名就是 URL 里的流名字
 * @return 1 = 启动失败；成功时一直 accept，Ctrl+C 结束
 * @note 一次服务一个客户端；文件发完后服务端关闭这个连接，回去 accept
 */
int runM2H264FileStream(const char *filePath);
