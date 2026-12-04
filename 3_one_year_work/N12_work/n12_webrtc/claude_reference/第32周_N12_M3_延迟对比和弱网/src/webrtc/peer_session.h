// 一个浏览器 = 一个 PeerSession：板子当 offer 方，建 PeerConnection → 加 DataChannel / 视频 track →
// 生成 offer 并等 ICE 收集完（不用 trickle，收集完一次性交换）→ 设置 answer → 等 connected
#pragma once

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include <rtc/rtc.hpp>

#include "source/access_unit_source.h"
#include "webrtc/h264_track_sender.h"
#include "webrtc/sdp_text.h"

class PeerSession {
public:
    explicit PeerSession(std::string requestedLogName);
    ~PeerSession();
    PeerSession(const PeerSession &) = delete;
    PeerSession &operator=(const PeerSession &) = delete;

    bool open(const rtc::Configuration &requestedConfig);
    // M1：建一个 DataChannel（至少要有一个 m-line 才能协商）；连上后回一句问候，收到 "ping:xxx" 回 "pong:xxx"
    bool addEchoDataChannel(const std::string &label);
    // M2：加一个 sendonly 的 H.264 视频 track（PT 96，fmtp 由 SPS 算）。收到 PLI 时在库的线程里调 onKeyFrameRequested
    bool addH264VideoTrack(const ParameterSets &parameterSets, std::function<void()> onKeyFrameRequested,
                           double dropPercent = 0);
    H264TrackSender &getVideoSender() { return videoSender; }

    bool createOfferAndWaitForGathering(int timeoutMs);
    SessionDescriptionText getLocalOffer() const;
    bool applyRemoteAnswer(const SessionDescriptionText &remoteAnswer);

    bool waitUntilConnected(int timeoutMs); // true = ICE 连通 + DTLS 握手都完成（PeerConnection::State::Connected）
    bool isConnected() const;
    bool hasEnded() const;                  // Failed / Disconnected / Closed
    std::string describeSelectedCandidatePair();
    void close();

private:
    std::shared_ptr<rtc::PeerConnection> peerConnectionPtr;
    const std::string logName;

    void onStateChanged(rtc::PeerConnection::State newState);
    void onGatheringStateChanged(rtc::PeerConnection::GatheringState newState);

    mutable std::mutex stateMutex;
    std::condition_variable stateChangedCondition;
    rtc::PeerConnection::State connectionState = rtc::PeerConnection::State::New;
    rtc::PeerConnection::GatheringState gatheringState = rtc::PeerConnection::GatheringState::New;
    std::shared_ptr<rtc::DataChannel> dataChannelPtr;
    std::shared_ptr<rtc::Track> videoTrackPtr;
    H264TrackSender videoSender;
};

const char *convertStateToText(rtc::PeerConnection::State state);
