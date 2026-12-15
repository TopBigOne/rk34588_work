#pragma once

#include <cstddef>
#include <cstdint>

/**
 * @brief 忽略 SIGPIPE 信号
 * @return 无
 * @note 往一个对方已经关闭的 socket 里 send，内核会给进程发 SIGPIPE，默认动作是结束进程。
 *       忽略之后 send 改成返回 -1、errno = EPIPE，由调用方处理。程序开头调一次
 */
void ignoreSigpipe();

/**
 * @brief 把 sizeBytes 个字节全部发出去
 * @param[in] socketFd  已连接的 TCP socket
 * @param[in] data      要发的字节
 * @param[in] sizeBytes 字节数
 * @return true = 全部发完；false = 出错（对方断开等），已打印日志
 * @note send 可能只发出一部分（返回值 < 要发的字节数），所以要循环发剩下的；被信号打断（EINTR）时重试
 */
bool sendAll(int socketFd, const uint8_t *data, size_t sizeBytes);
