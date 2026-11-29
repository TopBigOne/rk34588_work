#include "webrtc/peer_session.h"

#include <chrono>
#include <utility>
#include <variant>

#include "common/log.h"

namespace {

const char *convertGatheringStateToText(rtc::PeerConnection::GatheringState state) {
    switch (state) {
    case rtc::PeerConnection::GatheringState::New: return "new";
    case rtc::PeerConnection::GatheringState::InProgress: return "in-progress";
    case rtc::PeerConnection::GatheringState::Complete: return "complete";
    }
    return "?";
}

std::string describeCandidate(const rtc::Candidate &candidate) {
    const char *typeText = "?";
    switch (candidate.type()) {
    case rtc::Candidate::Type::Host: typeText = "host"; break;
    case rtc::Candidate::Type::ServerReflexive: typeText = "srflx"; break;
    case rtc::Candidate::Type::PeerReflexive: typeText = "prflx"; break;
    case rtc::Candidate::Type::Relayed: typeText = "relay"; break;
    default: break;
    }
    return candidate.address().value_or("?") + ":" + std::to_string(candidate.port().value_or(0)) + " (" + typeText +
           ")";
}

} // namespace

const char *convertStateToText(rtc::PeerConnection::State state) {
    switch (state) {
    case rtc::PeerConnection::State::New: return "new";
    case rtc::PeerConnection::State::Connecting: return "connecting";
    case rtc::PeerConnection::State::Connected: return "connected";
    case rtc::PeerConnection::State::Disconnected: return "disconnected";
    case rtc::PeerConnection::State::Failed: return "failed";
    case rtc::PeerConnection::State::Closed: return "closed";
    }
    return "?";
}

PeerSession::PeerSession(std::string requestedLogName) : logName(std::move(requestedLogName)) {}

PeerSession::~PeerSession() { close(); }

bool PeerSession::open(const rtc::Configuration &requestedConfig) {
    try {
        peerConnectionPtr = std::make_shared<rtc::PeerConnection>(requestedConfig);
    } catch (const std::exception &error) {
        LOGE(logName.c_str(), "创建 PeerConnection 失败：%s", error.what());
        return false;
    }
    // 回调在 libdatachannel 自己的线程里调用：这里只改状态、唤醒等待的线程，不做耗时的事。
    // 捕获 this 是安全的：close() 里先 resetCallbacks()，它会等正在执行的回调返回（推断：synchronized_callback 带锁）
    peerConnectionPtr->onStateChange([this](rtc::PeerConnection::State newState) { onStateChanged(newState); });
    peerConnectionPtr->onGatheringStateChange(
        [this](rtc::PeerConnection::GatheringState newState) { onGatheringStateChanged(newState); });
    return true;
}

bool PeerSession::addEchoDataChannel(const std::string &label) {
    try {
        dataChannelPtr = peerConnectionPtr->createDataChannel(label);
    } catch (const std::exception &error) {
        LOGE(logName.c_str(), "createDataChannel 失败：%s", error.what());
        return false;
    }
    // 回调里不能捕获 dataChannelPtr 本身（DataChannel 持有回调 → 回调持有 DataChannel，永远不释放），用 weak_ptr
    std::weak_ptr<rtc::DataChannel> weakChannelPtr = dataChannelPtr;
    const std::string tag = logName;
    dataChannelPtr->onOpen([weakChannelPtr, tag]() {
        LOGI(tag.c_str(), "DataChannel 打开了（DTLS 之上的 SCTP 通了）");
        if (auto channelPtr = weakChannelPtr.lock()) {
            channelPtr->send(std::string("hello from RK3588"));
        }
    });
    dataChannelPtr->onMessage([weakChannelPtr, tag](rtc::message_variant message) {
        if (!std::holds_alternative<std::string>(message)) {
            return;
        }
        const std::string &text = std::get<std::string>(message);
        if (text.rfind("ping:", 0) == 0) {
            if (auto channelPtr = weakChannelPtr.lock()) {
                channelPtr->send("pong:" + text.substr(5));
            }
        } else {
            LOGI(tag.c_str(), "DataChannel 收到：%s", text.c_str());
        }
    });
    return true;
}

bool PeerSession::addH264VideoTrack(const ParameterSets &parameterSets, std::function<void()> onKeyFrameRequested,
                                    double dropPercent) {
    const std::string fmtp = buildH264FmtpFromSps(parameterSets.sps);
    if (fmtp.empty()) {
        LOGE(logName.c_str(), "SPS 太短，算不出 profile-level-id");
        return false;
    }
    // SSRC 随便取一个固定值就行（一个会话里只有这一路流）；cname 是 RTCP 里标识“同一个发送端”的名字
    constexpr uint32_t kVideoSsrc = 0x4E313221; // "N12!"
    const std::string cname = "n12-board";
    rtc::Description::Video videoDescription("video", rtc::Description::Direction::SendOnly);
    videoDescription.addH264Codec(96, fmtp); // 同时会加 a=rtcp-fb:96 nack、nack pli（libdatachannel 自动加）
    videoDescription.addSSRC(kVideoSsrc, cname, "n12-stream", "n12-video");
    try {
        videoTrackPtr = peerConnectionPtr->addTrack(videoDescription);
    } catch (const std::exception &error) {
        LOGE(logName.c_str(), "addTrack 失败：%s", error.what());
        return false;
    }
    const std::string tag = logName;
    videoTrackPtr->onOpen([tag]() { LOGI(tag.c_str(), "视频 track 打开了（SRTP 密钥已经由 DTLS 协商好）"); });
    LOGI(logName.c_str(), "视频 track：H.264 PT 96，%s", fmtp.c_str());
    return videoSender.attachToTrack(videoTrackPtr, kVideoSsrc, cname, std::move(onKeyFrameRequested), dropPercent);
}

bool PeerSession::createOfferAndWaitForGathering(int timeoutMs) {
    // Configuration 里设了 disableAutoNegotiation，所以要自己调 setLocalDescription；
    // 它生成 offer 并开始收集 candidate
    peerConnectionPtr->setLocalDescription(rtc::Description::Type::Offer);
    std::unique_lock<std::mutex> lock(stateMutex);
    const bool isComplete = stateChangedCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs),
        [this] { return gatheringState == rtc::PeerConnection::GatheringState::Complete; });
    if (!isComplete) {
        LOGE(logName.c_str(), "%d ms 内 ICE candidate 没收集完", timeoutMs);
    }
    return isComplete;
}

SessionDescriptionText PeerSession::getLocalOffer() const {
    // 收集完以后 localDescription() 里已经带上了所有 a=candidate 行
    const auto localDescription = peerConnectionPtr->localDescription();
    if (!localDescription) {
        return {};
    }
    return {localDescription->typeString(), std::string(*localDescription)};
}

bool PeerSession::applyRemoteAnswer(const SessionDescriptionText &remoteAnswer) {
    if (remoteAnswer.type != "answer") {
        LOGE(logName.c_str(), "对方发来的是 %s，不是 answer", remoteAnswer.type.c_str());
        return false;
    }
    try {
        peerConnectionPtr->setRemoteDescription(rtc::Description(remoteAnswer.sdp, remoteAnswer.type));
    } catch (const std::exception &error) {
        LOGE(logName.c_str(), "setRemoteDescription 失败：%s", error.what());
        return false;
    }
    LOGI(logName.c_str(), "已设置 answer（对方 %d 个 candidate），开始 ICE 连通检查", countSdpCandidateLines(remoteAnswer.sdp));
    return true;
}

bool PeerSession::waitUntilConnected(int timeoutMs) {
    std::unique_lock<std::mutex> lock(stateMutex);
    stateChangedCondition.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] {
        return connectionState == rtc::PeerConnection::State::Connected ||
               connectionState == rtc::PeerConnection::State::Failed ||
               connectionState == rtc::PeerConnection::State::Closed;
    });
    return connectionState == rtc::PeerConnection::State::Connected;
}

bool PeerSession::isConnected() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return connectionState == rtc::PeerConnection::State::Connected;
}

bool PeerSession::hasEnded() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return connectionState == rtc::PeerConnection::State::Failed ||
           connectionState == rtc::PeerConnection::State::Disconnected ||
           connectionState == rtc::PeerConnection::State::Closed;
}

std::string PeerSession::describeSelectedCandidatePair() {
    rtc::Candidate localCandidate;
    rtc::Candidate remoteCandidate;
    if (!peerConnectionPtr || !peerConnectionPtr->getSelectedCandidatePair(&localCandidate, &remoteCandidate)) {
        return "（还没有选中的 candidate 对）";
    }
    return "本端 " + describeCandidate(localCandidate) + " ↔ 对端 " + describeCandidate(remoteCandidate);
}

void PeerSession::close() {
    if (!peerConnectionPtr) {
        return;
    }
    if (dataChannelPtr) {
        dataChannelPtr->resetCallbacks();
    }
    if (videoTrackPtr) {
        videoTrackPtr->resetCallbacks();
    }
    peerConnectionPtr->resetCallbacks();
    peerConnectionPtr->close();
    dataChannelPtr.reset();
    videoTrackPtr.reset();
    peerConnectionPtr.reset();
}

void PeerSession::onStateChanged(rtc::PeerConnection::State newState) {
    LOGI(logName.c_str(), "PeerConnection state: %s", convertStateToText(newState));
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        connectionState = newState;
    }
    stateChangedCondition.notify_all();
}

void PeerSession::onGatheringStateChanged(rtc::PeerConnection::GatheringState newState) {
    LOGI(logName.c_str(), "ICE gathering: %s", convertGatheringStateToText(newState));
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        gatheringState = newState;
    }
    stateChangedCondition.notify_all();
}
