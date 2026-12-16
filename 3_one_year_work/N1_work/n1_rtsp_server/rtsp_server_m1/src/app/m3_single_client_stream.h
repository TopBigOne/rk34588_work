#pragma once

/**
 * @brief M3 入口：单客户端，源是文件（H.264 / H.265）或摄像头 + MPP 编码
 * @param[in] argc 同 main
 * @param[in] argv argv[2] = "file" 或 "camera"；
 *                 file：argv[3] = 文件路径（不写用 kDefaultH265FilePath），argv[4] = "--loop"（可选）；
 *                 camera：argv[3] = "h264"（默认）或 "h265"
 * @return 1 = 启动失败；成功时一直 accept，Ctrl+C 结束
 */
int runM3SingleClientStream(int argc, char **argv);

/**
 * @brief 打开文件源，一次服务一个客户端；每个新客户端从第 0 帧开始看
 * @param[in] filePath   Annex B 文件，按扩展名判断 H.264 / H.265
 * @param[in] shouldLoop true = 文件读完从头再来
 * @return 1 = 启动失败
 * @note m2 入口也用它（m2 = H.264 文件、不循环）
 */
int runSingleClientFileStream(const char *filePath, bool shouldLoop);
