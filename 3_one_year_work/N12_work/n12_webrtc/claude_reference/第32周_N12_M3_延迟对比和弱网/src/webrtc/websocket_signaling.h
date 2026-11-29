// WebSocket 信令：板子上用 libdatachannel 自带的 rtc::WebSocketServer 监听 8000，Mac 上 adb forward tcp:8000 过来。
// 网页连上 → 板子发 {"type":"offer",...} → 网页回 {"type":"answer",...}。只传 SDP，不传媒体
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include <rtc/rtc.hpp>

#include "webrtc/sdp_text.h"

class SignalingConnection {
public:
    explicit SignalingConnection(std::shared_ptr<rtc::WebSocket> requestedSocketPtr);
    ~SignalingConnection();
    SignalingConnection(const SignalingConnection &) = delete;
    SignalingConnection &operator=(const SignalingConnection &) = delete;

    // 在 onOpen 之前调用一次：把 WebSocket 的回调接到本对象（回调里只持有 weak_ptr）
    static void attachCallbacks(const std::shared_ptr<SignalingConnection> &connectionPtr,
                                std::function<void(std::shared_ptr<SignalingConnection>)> onOpened);

    bool sendText(const std::string &text);
    bool waitForText(std::string &outputText, int timeoutMs); // false = 超时或连接已关
    bool isClosed() const;
    void close();

private:
    std::shared_ptr<rtc::WebSocket> socketPtr;
    mutable std::mutex mutex;
    std::condition_variable textArrivedCondition;
    std::deque<std::string> receivedTexts;
    bool hasClosed = false;
};

class WebSocketSignalingServer {
public:
    WebSocketSignalingServer() = default;
    ~WebSocketSignalingServer();
    WebSocketSignalingServer(const WebSocketSignalingServer &) = delete;
    WebSocketSignalingServer &operator=(const WebSocketSignalingServer &) = delete;

    bool start(uint16_t requestedPort);
    // 等下一个打开的 WebSocket 连接；超时或已 stop 返回 nullptr
    std::shared_ptr<SignalingConnection> waitForNewConnection(int timeoutMs);
    void stop();

private:
    std::unique_ptr<rtc::WebSocketServer> serverPtr;
    std::mutex mutex;
    std::condition_variable connectionArrivedCondition;
    std::deque<std::shared_ptr<SignalingConnection>> openedConnectionPtrs;
    std::deque<std::shared_ptr<SignalingConnection>> pendingConnectionPtrs; // 已连上、还没 onOpen 的
    bool isStopped = false;
};

// 发 offer、等 answer（期间收到的别的消息忽略）。true = 拿到了 answer
bool exchangeOfferForAnswer(SignalingConnection &connection, const SessionDescriptionText &localOffer,
                            SessionDescriptionText &remoteAnswer, int timeoutMs);
