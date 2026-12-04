// 把 H.264 帧交给 libdatachannel 的视频 track。处理链（发方向 outgoing 从前往后，收方向 incoming 处理 RTCP）：
//   H264RtpPacketizer（按起始码切 NAL，大 NAL 用 FU-A 分片，加 RTP 头）
//   → RtcpSrReporter（定期发 SR：RTP 时间戳和墙上时间的对应关系）
//   → RtcpNackResponder（留着最近发出的 RTP 包，收到 NACK 就重发）
//   → PliHandler（收到 PLI / FIR 就回调 onKeyFrameRequested）
//   → RtcpFeedbackCounter（我们自己写的：只数 NACK、PLI，打印统计用）
//   → RtpPacketDropper（M3 测试用：按比例丢 RTP；dropPercent = 0 时不挂）
// SRTP 加密不在这条链里，在更底层的传输里做
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include <rtc/rtc.hpp>

#include "source/access_unit_source.h"
#include "webrtc/rtcp_feedback_parser.h"
#include "webrtc/rtp_packet_dropper.h"

// 只读不改的 RTCP 处理器：解析收到的复合 RTCP 包，数 NACK（PT 205，FMT 1）和 PLI（PT 206，FMT 1）
class RtcpFeedbackCounter final : public rtc::MediaHandler {
public:
    void incoming(rtc::message_vector &messages, const rtc::message_callback &send) override;
    RtcpFeedbackCounts getCounts() const;

private:
    std::atomic<int64_t> nackPacketCount{0};
    std::atomic<int64_t> nackedSequenceCount{0};
    std::atomic<int64_t> pliCount{0};
};

class H264TrackSender {
public:
    // 在 setLocalDescription 之前调用：给 track 挂好处理链。onKeyFrameRequested 在 libdatachannel 的线程里调用
    bool attachToTrack(std::shared_ptr<rtc::Track> requestedTrackPtr, uint32_t ssrc, const std::string &cname,
                       std::function<void()> onKeyFrameRequested, double dropPercent = 0);
    // 一帧 → 拼成 Annex-B 交给 track。还没打开（DTLS 没完成）时不发；
    // 新连接在第一个关键帧之前的 P 帧也不发（浏览器没有参考帧，解了也是花的）。返回 true = 真的发出去了
    bool sendAccessUnit(const AccessUnit &accessUnit, const ParameterSets &parameterSets, int64_t ptsUs);

    int64_t getSentFrameCount() const { return sentFrameCount; }
    int64_t getSentBytes() const { return sentBytes; }
    int64_t getSkippedBeforeKeyFrameCount() const { return skippedBeforeKeyFrameCount; }
    RtcpFeedbackCounts getFeedbackCounts() const;
    int64_t getDroppedRtpCount() const { return dropperPtr ? dropperPtr->getDroppedCount() : 0; }

private:
    std::shared_ptr<rtc::Track> trackPtr;
    std::shared_ptr<rtc::RtpPacketizationConfig> rtpConfigPtr;
    std::shared_ptr<RtcpFeedbackCounter> feedbackCounterPtr;
    std::shared_ptr<RtpPacketDropper> dropperPtr;
    bool hasSentKeyFrame = false;
    int64_t sentFrameCount = 0;
    int64_t sentBytes = 0;
    int64_t skippedBeforeKeyFrameCount = 0;
};
