#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#include "source/access_unit_source.h"

struct MediaPushTarget {      // 推给谁：来自 INVITE 的 SDP
    std::string receiverIp;   // c=
    int receiverPort = 0;     // m=video 端口
    uint32_t ssrc = 0;        // y= 的十进制数
    int localRtpPort = 0;     // 我们在 SDP 应答里写的本地端口
    int fps = 30;             // 文件源没有采集时间，按帧号 × (1/fps) 算时间戳
    int dropEveryNthPacket = 0; // 故障注入，0 = 不丢
};

// 推流线程：源 → Annex-B → PS → RTP。gb28181 只通过它启停推流
class MediaPushSession {
public:
    MediaPushSession(std::unique_ptr<AccessUnitSource> requestedSourcePtr, const MediaPushTarget &requestedTarget);
    ~MediaPushSession();
    MediaPushSession(const MediaPushSession &) = delete;
    MediaPushSession &operator=(const MediaPushSession &) = delete;

    bool start(); // 起推流线程
    void stop();  // 置停止标志、join；可重复调

    bool isRunning() const { return isThreadRunning.load(); }
    int64_t getSentFrameCount() const { return sentFrameCount.load(); }

private:
    void runPushLoop();

    std::unique_ptr<AccessUnitSource> sourcePtr;
    MediaPushTarget target;
    std::thread pushThread;
    std::atomic<bool> isStopRequested{false};
    std::atomic<bool> isThreadRunning{false};
    std::atomic<int64_t> sentFrameCount{0};
};
