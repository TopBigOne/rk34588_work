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

void ignoreSigpipe() {
    signal(SIGPIPE, SIG_IGN);
}

bool sendAll(int socketFd, const uint8_t *data, size_t sizeBytes) {
    size_t sentBytes = 0;
    while (sentBytes < sizeBytes) {
        // 返回值：实际发出（拷进内核发送缓冲区）的字节数，可能小于要求的；-1 = 出错，看 errno
        const ssize_t ret = send(socketFd, data + sentBytes, sizeBytes - sentBytes, kSendFlags);
        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOGW(kTag, "send 失败（fd=%d）：%s", socketFd, strerror(errno));
            return false;
        }
        sentBytes += static_cast<size_t>(ret);
    }
    return true;
}
