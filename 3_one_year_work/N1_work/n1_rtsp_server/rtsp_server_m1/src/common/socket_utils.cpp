#include "common/socket_utils.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/socket.h>

#include "common/log.h"

static const char *const kTag = "Socket";

// Linux 上 send 可以带 MSG_NOSIGNAL（这一次 send 不产生 SIGPIPE）；macOS 没有这个 flag，靠 ignoreSigpipe
#ifdef MSG_NOSIGNAL
static constexpr int kSendFlags = MSG_NOSIGNAL;
#else
static constexpr int kSendFlags = 0;
#endif

// 两个函数的说明见 socket_utils.h
void ignoreSigpipe() {
    // signal(信号, 处理方式)：SIG_IGN = 忽略。往已经被对方关掉的 TCP 连接 send 时，内核给进程发 SIGPIPE，
    // 默认处理是结束进程；忽略之后 send 改成返回 -1，errno = EPIPE，由 sendAll 打日志返回 false
    signal(SIGPIPE, SIG_IGN);
}

bool sendAll(int socketFd, const uint8_t *data, size_t sizeBytes) {
    // send 不保证一次发完：返回值可能小于要求的字节数（阻塞 socket 一般会等到全部拷进内核，
    // 但被信号打断时可能只拷了一部分），所以循环发到全部发出为止。一帧 IDR 拼起来有 90 KB 左右，一次发的量不小
    size_t sentBytes = 0;
    while (sentBytes < sizeBytes) {
        // 返回值：实际发出（拷进内核发送缓冲区）的字节数，可能小于要求的；-1 = 出错，看 errno
        const ssize_t ret = send(socketFd, data + sentBytes, sizeBytes - sentBytes, kSendFlags);
        if (ret < 0) {
            if (errno == EINTR) { // 被信号打断，还没发出任何字节，重发
                continue;
            }
            // 常见：EPIPE / ECONNRESET = 对方已经断开
            LOGW(kTag, "send 失败（fd=%d）：%s", socketFd, strerror(errno));
            return false;
        }
        sentBytes += static_cast<size_t>(ret);
    }
    return true;
}
