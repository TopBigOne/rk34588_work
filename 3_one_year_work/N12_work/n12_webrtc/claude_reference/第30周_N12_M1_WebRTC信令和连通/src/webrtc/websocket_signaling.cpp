#include "webrtc/websocket_signaling.h"

#include <chrono>
#include <utility>
#include <variant>

#include "common/log.h"

static const char *kTag = "Signaling";

SignalingConnection::SignalingConnection(std::shared_ptr<rtc::WebSocket> requestedSocketPtr)
    : socketPtr(std::move(requestedSocketPtr)) {}

SignalingConnection::~SignalingConnection() { close(); }

void SignalingConnection::attachCallbacks(const std::shared_ptr<SignalingConnection> &connectionPtr,
                                          std::function<void(std::shared_ptr<SignalingConnection>)> onOpened) {
    std::weak_ptr<SignalingConnection> weakConnectionPtr = connectionPtr;
    auto &socket = *connectionPtr->socketPtr;
    socket.onOpen([weakConnectionPtr, onOpened]() {
        if (auto openedConnectionPtr = weakConnectionPtr.lock()) {
            onOpened(openedConnectionPtr);
        }
    });
    socket.onMessage([weakConnectionPtr](rtc::message_variant message) {
        auto openedConnectionPtr = weakConnectionPtr.lock();
        if (!openedConnectionPtr || !std::holds_alternative<std::string>(message)) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(openedConnectionPtr->mutex);
            openedConnectionPtr->receivedTexts.push_back(std::get<std::string>(message));
        }
        openedConnectionPtr->textArrivedCondition.notify_all();
    });
    socket.onClosed([weakConnectionPtr]() {
        if (auto closedConnectionPtr = weakConnectionPtr.lock()) {
            {
                std::lock_guard<std::mutex> lock(closedConnectionPtr->mutex);
                closedConnectionPtr->hasClosed = true;
            }
            closedConnectionPtr->textArrivedCondition.notify_all();
        }
    });
    socket.onError([](const std::string &error) { LOGW(kTag, "WebSocket 出错：%s", error.c_str()); });
}

bool SignalingConnection::sendText(const std::string &text) {
    try {
        return socketPtr->send(text);
    } catch (const std::exception &error) {
        LOGE(kTag, "WebSocket 发送失败：%s", error.what());
        return false;
    }
}

bool SignalingConnection::waitForText(std::string &outputText, int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex);
    textArrivedCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                  [this] { return hasClosed || !receivedTexts.empty(); });
    if (receivedTexts.empty()) {
        return false;
    }
    outputText = std::move(receivedTexts.front());
    receivedTexts.pop_front();
    return true;
}

bool SignalingConnection::isClosed() const {
    std::lock_guard<std::mutex> lock(mutex);
    return hasClosed;
}

void SignalingConnection::close() {
    if (!socketPtr) {
        return;
    }
    socketPtr->resetCallbacks();
    socketPtr->close();
    {
        std::lock_guard<std::mutex> lock(mutex);
        hasClosed = true;
    }
    textArrivedCondition.notify_all();
}

WebSocketSignalingServer::~WebSocketSignalingServer() { stop(); }

bool WebSocketSignalingServer::start(uint16_t requestedPort) {
    rtc::WebSocketServer::Configuration serverConfig;
    serverConfig.port = requestedPort;
    serverConfig.enableTls = false; // 浏览器从 http://localhost 页面连 ws://localhost，不需要 TLS
    try {
        serverPtr = std::make_unique<rtc::WebSocketServer>(serverConfig);
    } catch (const std::exception &error) {
        LOGE(kTag, "WebSocket 服务监听 %u 失败：%s", requestedPort, error.what());
        return false;
    }
    serverPtr->onClient([this](std::shared_ptr<rtc::WebSocket> clientSocketPtr) {
        LOGI(kTag, "有 WebSocket 客户端连进来：%s", clientSocketPtr->remoteAddress().value_or("?").c_str());
        auto connectionPtr = std::make_shared<SignalingConnection>(clientSocketPtr);
        SignalingConnection::attachCallbacks(connectionPtr, [this](std::shared_ptr<SignalingConnection> openedPtr) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                openedConnectionPtrs.push_back(std::move(openedPtr));
            }
            connectionArrivedCondition.notify_all();
        });
        // onOpen 触发之前没有别人持有 connectionPtr：先放进一个“等打开”的列表里保活（推断：onClient 时 socket 可能还没 open）
        std::lock_guard<std::mutex> lock(mutex);
        pendingConnectionPtrs.push_back(connectionPtr);
    });
    LOGI(kTag, "WebSocket 信令服务在 %u 端口监听", serverPtr->port());
    return true;
}

std::shared_ptr<SignalingConnection> WebSocketSignalingServer::waitForNewConnection(int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex);
    connectionArrivedCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                        [this] { return isStopped || !openedConnectionPtrs.empty(); });
    if (isStopped || openedConnectionPtrs.empty()) {
        return nullptr;
    }
    auto connectionPtr = openedConnectionPtrs.front();
    openedConnectionPtrs.pop_front();
    // 已经打开的连接从“等打开”的列表里去掉，顺便清掉已经关闭的
    for (auto iterator = pendingConnectionPtrs.begin(); iterator != pendingConnectionPtrs.end();) {
        if (*iterator == connectionPtr || (*iterator)->isClosed()) {
            iterator = pendingConnectionPtrs.erase(iterator);
        } else {
            ++iterator;
        }
    }
    return connectionPtr;
}

void WebSocketSignalingServer::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (isStopped) {
            return;
        }
        isStopped = true;
    }
    connectionArrivedCondition.notify_all();
    if (serverPtr) {
        serverPtr->stop();
        serverPtr.reset();
    }
    std::lock_guard<std::mutex> lock(mutex);
    openedConnectionPtrs.clear();
    pendingConnectionPtrs.clear();
}

bool exchangeOfferForAnswer(SignalingConnection &connection, const SessionDescriptionText &localOffer,
                            SessionDescriptionText &remoteAnswer, int timeoutMs) {
    if (!connection.sendText(convertDescriptionToJsonLine(localOffer))) {
        return false;
    }
    LOGI(kTag, "offer 已发给网页（%d 个 candidate），等 answer", countSdpCandidateLines(localOffer.sdp));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto leftMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        std::string receivedText;
        if (!connection.waitForText(receivedText, static_cast<int>(leftMs))) {
            break;
        }
        if (parseDescriptionFromJsonLine(receivedText, remoteAnswer) && remoteAnswer.type == "answer") {
            return true;
        }
        LOGW(kTag, "忽略不是 answer 的消息：%.80s", receivedText.c_str());
    }
    LOGE(kTag, "%d ms 内没等到 answer（网页关了？）", timeoutMs);
    return false;
}
