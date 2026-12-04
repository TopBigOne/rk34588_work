#include "webrtc/webrtc_live_service.h"

#include <string>
#include <utility>

#include "webrtc/rtc_defaults.h"
#include "common/log.h"
#include "common/time_utils.h"

static const char *kTag = "WebRtcLive";

WebRtcLiveService::~WebRtcLiveService() { stop(); }

bool WebRtcLiveService::start(AccessUnitSource &requestedSource, const WebRtcLiveOptions &requestedOptions) {
    source = &requestedSource;
    options = requestedOptions;
    if (!signalingServer.start(options.signalingPort)) {
        return false;
    }
    lastPrintUs = getSteadyTimeUs();
    signalingThread = std::thread([this] { runSignalingLoop(); });
    LOGI(kTag, "等网页连接（PLI → IDR：%s）", options.shouldForwardPliToSource ? "开" : "关");
    return true;
}

void WebRtcLiveService::runSignalingLoop() {
    while (!isStopping) {
        std::shared_ptr<SignalingConnection> connectionPtr = signalingServer.waitForNewConnection(500);
        if (!connectionPtr) {
            continue;
        }
        std::shared_ptr<PeerSession> newSessionPtr = createSessionForConnection(*connectionPtr);
        if (!newSessionPtr) {
            continue;
        }
        std::shared_ptr<PeerSession> oldSessionPtr;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            oldSessionPtr = std::move(activeSessionPtr);
            activeSessionPtr = newSessionPtr;
        }
        if (oldSessionPtr) {
            LOGI(kTag, "新的网页连上了，关掉旧会话");
            oldSessionPtr->close(); // 在锁外关：close 会等库的回调结束
        }
    }
}

std::shared_ptr<PeerSession> WebRtcLiveService::createSessionForConnection(SignalingConnection &connection) {
    const std::string sessionName = "Viewer" + std::to_string(++sessionCount);
    auto sessionPtr = std::make_shared<PeerSession>(sessionName);
    // PLI 回调在 libdatachannel 的线程里：只数一下、置一个原子标志，不碰 MPP
    auto onKeyFrameRequested = [this, sessionName]() {
        ++pliReceivedCount;
        if (options.shouldForwardPliToSource) {
            ++keyFrameRequestedCount;
            source->requestKeyFrame();
            LOGI(sessionName.c_str(), "收到 PLI → 请求 IDR");
        } else {
            LOGI(sessionName.c_str(), "收到 PLI（PLI → IDR 已关，不处理）");
        }
    };
    const int64_t startUs = getSteadyTimeUs();
    if (!sessionPtr->open(makeLanRtcConfig()) ||
        !sessionPtr->addH264VideoTrack(source->getParameterSets(), onKeyFrameRequested, options.dropPercent) ||
        !sessionPtr->addEchoDataChannel("n12") || !sessionPtr->createOfferAndWaitForGathering(kIceGatheringTimeoutMs)) {
        return nullptr;
    }
    SessionDescriptionText remoteAnswer;
    if (!exchangeOfferForAnswer(connection, sessionPtr->getLocalOffer(), remoteAnswer, kAnswerTimeoutMs) ||
        !sessionPtr->applyRemoteAnswer(remoteAnswer)) {
        return nullptr;
    }
    if (!sessionPtr->waitUntilConnected(kConnectTimeoutMs)) {
        LOGE(sessionName.c_str(), "没连上（同一个局域网吗？）");
        return nullptr;
    }
    LOGI(sessionName.c_str(), "connected：从网页连上信令起 %.1f ms，%s",
         static_cast<double>(getSteadyTimeUs() - startUs) / 1000.0, sessionPtr->describeSelectedCandidatePair().c_str());
    return sessionPtr;
}

bool WebRtcLiveService::sendAccessUnit(const AccessUnit &accessUnit, int64_t ptsUs) {
    std::shared_ptr<PeerSession> sessionPtr;
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        if (activeSessionPtr && activeSessionPtr->hasEnded()) {
            LOGI(kTag, "浏览器断开了，等下一个连接");
            activeSessionPtr.reset();
        }
        sessionPtr = activeSessionPtr;
    }
    if (!sessionPtr) {
        return false;
    }
    return sessionPtr->getVideoSender().sendAccessUnit(accessUnit, source->getParameterSets(), ptsUs);
}

void WebRtcLiveService::printStats() {
    std::shared_ptr<PeerSession> sessionPtr;
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        sessionPtr = activeSessionPtr;
    }
    const int64_t nowUs = getSteadyTimeUs();
    const double seconds = static_cast<double>(nowUs - lastPrintUs) / 1e6;
    lastPrintUs = nowUs;
    if (!sessionPtr) {
        lastPrintedFrameCount = 0;
        lastPrintedBytes = 0;
        LOGI(kTag, "没有连上的浏览器");
        return;
    }
    H264TrackSender &sender = sessionPtr->getVideoSender();
    const RtcpFeedbackCounts feedbackCounts = sender.getFeedbackCounts();
    const int64_t frameCount = sender.getSentFrameCount();
    const int64_t sentBytes = sender.getSentBytes();
    LOGI(kTag, "已发 %lld 帧（%.1f fps，%.0f kbps），首个关键帧前跳过 %lld 帧；收到 NACK %lld 个（要求重发 %lld 个包），PLI %lld 个，请求 IDR %lld 次；测试丢包 %lld 个",
         static_cast<long long>(frameCount),
         static_cast<double>(frameCount - lastPrintedFrameCount) / seconds,
         static_cast<double>(sentBytes - lastPrintedBytes) * 8 / 1000 / seconds,
         static_cast<long long>(sender.getSkippedBeforeKeyFrameCount()),
         static_cast<long long>(feedbackCounts.nackPacketCount),
         static_cast<long long>(feedbackCounts.nackedSequenceCount), static_cast<long long>(feedbackCounts.pliCount),
         static_cast<long long>(keyFrameRequestedCount.load()),
         static_cast<long long>(sender.getDroppedRtpCount()));
    lastPrintedFrameCount = frameCount;
    lastPrintedBytes = sentBytes;
}

void WebRtcLiveService::stop() {
    if (isStopping.exchange(true)) {
        return;
    }
    signalingServer.stop();
    if (signalingThread.joinable()) {
        signalingThread.join();
    }
    std::shared_ptr<PeerSession> sessionPtr;
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        sessionPtr = std::move(activeSessionPtr);
    }
    if (sessionPtr) {
        sessionPtr->close();
    }
}
