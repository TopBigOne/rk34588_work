#pragma once

#include "common/video_codec.h"
#include "net/tcp_socket.h"
#include "pipeline/access_unit_queue.h"

// 一个浏览器连接 = 一个会话：HTTP 响应头（chunked）→ FLV 头 → sequence header → 等到关键帧 → 一帧一个 chunk
class HttpFlvSession {
public:
    // 一直发到客户端断开或队列被 abort。时间戳按本会话第一帧归零
    void runUntilDisconnected(TcpSocket &clientSocket, AccessUnitQueue &sessionQueue,
                              const ParameterSets &parameterSets);

    int64_t getSentFrameCount() const { return sentFrameCount; }

private:
    int64_t sentFrameCount = 0;
};
