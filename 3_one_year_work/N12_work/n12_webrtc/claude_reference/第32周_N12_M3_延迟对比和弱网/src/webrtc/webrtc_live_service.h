// WebRTC 直播服务：信令线程等网页连上 → 建一个新的 PeerSession（视频 track + DataChannel）→ 交换 SDP → 连上后替换掉旧会话。
// 一次只服务一个浏览器：新网页连进来（比如刷新），旧会话关掉。
// 帧循环线程调 sendAccessUnit；PLI 回调（libdatachannel 线程）只调 source.requestKeyFrame()
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

#include "source/access_unit_source.h"
#include "webrtc/peer_session.h"
#include "webrtc/websocket_signaling.h"

struct WebRtcLiveOptions {
    uint16_t signalingPort = 8000;
    bool shouldForwardPliToSource = true; // false = 收到 PLI 只记一笔，不让编码器出 IDR（M2 的对比实验）
    double dropPercent = 0;               // M3：发送端随机丢多少 % 的 RTP 包（0 = 不丢）
};

class WebRtcLiveService {
public:
    WebRtcLiveService() = default;
    ~WebRtcLiveService();
    WebRtcLiveService(const WebRtcLiveService &) = delete;
    WebRtcLiveService &operator=(const WebRtcLiveService &) = delete;

    // source 要活得比本对象久（stop() 之后才能销毁 source）
    bool start(AccessUnitSource &requestedSource, const WebRtcLiveOptions &requestedOptions);
    // 有连上的浏览器就发，没有就丢掉。返回 true = 发出去了
    bool sendAccessUnit(const AccessUnit &accessUnit, int64_t ptsUs);
    void printStats();
    void stop();

private:
    void runSignalingLoop();
    std::shared_ptr<PeerSession> createSessionForConnection(SignalingConnection &connection);

    AccessUnitSource *source = nullptr;
    WebRtcLiveOptions options;
    WebSocketSignalingServer signalingServer;
    std::thread signalingThread;
    std::atomic<bool> isStopping{false};

    std::mutex sessionMutex;
    std::shared_ptr<PeerSession> activeSessionPtr;
    int sessionCount = 0;

    std::atomic<int64_t> pliReceivedCount{0};
    std::atomic<int64_t> keyFrameRequestedCount{0};
    int64_t lastPrintedFrameCount = 0;
    int64_t lastPrintedBytes = 0;
    int64_t lastPrintUs = 0;
};
