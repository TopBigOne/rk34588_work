#pragma once

#include <cstdint>

/**
 * 监听一个 TCP 端口，接受客户端连接。M1 只负责 listen / accept，会话由调用方处理。
 */
class RtspServer {
public:
    RtspServer() = default;
    ~RtspServer();
    RtspServer(const RtspServer &) = delete;
    RtspServer &operator=(const RtspServer &) = delete;

    /**
     * @brief 在所有网卡的 port 端口上监听
     * @param[in] port 端口，例如 8554
     * @return true = 成功；false = 失败（端口被占等），已打印日志
     */
    bool listenOnPort(uint16_t port);

    /**
     * @brief 阻塞等一个新连接
     * @return 新连接的 fd（调用方负责 close）；-1 = 失败
     */
    int acceptClient();

    /**
     * @brief 最多等 timeoutMs 毫秒的新连接（m4 用：没有新连接时也能定期回收已结束的会话）
     * @param[in] timeoutMs 超时，单位毫秒
     * @return 新连接的 fd；-1 = 超时或失败
     */
    int acceptClientWithTimeout(int timeoutMs);

private:
    int listenSocketFd = -1;
};
