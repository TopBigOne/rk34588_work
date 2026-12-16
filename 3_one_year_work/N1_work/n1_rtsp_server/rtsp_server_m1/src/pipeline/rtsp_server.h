#pragma once

#include <cstdint>

/**
 * 监听一个 TCP 端口，接受客户端连接。M1 只负责 listen / accept，会话由调用方处理。
 */
class RtspServer {
public:
    RtspServer() = default;
    /**
     * @brief close 监听 socket（如果打开过）
     */
    ~RtspServer();
    // 不能拷贝：独占一个监听 socket，拷贝出两份会 close 两次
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
     * @note 必须先 listenOnPort 成功。返回的是一个新 fd，专门和这个客户端通信；监听 socket 继续等下一个
     */
    int acceptClient();

private:
    int listenSocketFd = -1; // 监听 socket，只用来 accept，不收发数据；-1 = 还没打开
};
