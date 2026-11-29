#include "webrtc/h264_track_sender.h"

#include <chrono>
#include <utility>

#include "common/log.h"

static const char *kTag = "H264TrackSender";

void RtcpFeedbackCounter::incoming(rtc::message_vector &messages, [[maybe_unused]] const rtc::message_callback &send) {
    // 只数不改：messages 原样留给链上后面的处理器。我们的 track 是 sendonly，收到的只有 RTCP（RTP 的 PT 是 96，不会撞上 205/206）
    for (const rtc::message_ptr &messagePtr : messages) {
        RtcpFeedbackCounts counts;
        countRtcpFeedback(reinterpret_cast<const uint8_t *>(messagePtr->data()), messagePtr->size(), counts);
        nackPacketCount += counts.nackPacketCount;
        nackedSequenceCount += counts.nackedSequenceCount;
        pliCount += counts.pliCount;
    }
}

RtcpFeedbackCounts RtcpFeedbackCounter::getCounts() const {
    return {nackPacketCount.load(), nackedSequenceCount.load(), pliCount.load()};
}

bool H264TrackSender::attachToTrack(std::shared_ptr<rtc::Track> requestedTrackPtr, uint32_t ssrc,
                                    const std::string &cname, std::function<void()> onKeyFrameRequested,
                                    double dropPercent) {
    trackPtr = std::move(requestedTrackPtr);
    // RTP 参数：SSRC（这路流的编号）、cname、PT 96（和 SDP 的 a=rtpmap:96 一致）、时钟 90 kHz
    rtpConfigPtr = std::make_shared<rtc::RtpPacketizationConfig>(ssrc, cname, 96, rtc::H264RtpPacketizer::ClockRate);
    // StartSequence：MPP 输出的是 Annex-B（00 00 00 01 或 00 00 01 分隔），不是“4 字节长度”分隔
    auto packetizerPtr =
        std::make_shared<rtc::H264RtpPacketizer>(rtc::H264RtpPacketizer::Separator::StartSequence, rtpConfigPtr);
    packetizerPtr->addToChain(std::make_shared<rtc::RtcpSrReporter>(rtpConfigPtr));
    packetizerPtr->addToChain(std::make_shared<rtc::RtcpNackResponder>());
    packetizerPtr->addToChain(std::make_shared<rtc::PliHandler>(std::move(onKeyFrameRequested)));
    feedbackCounterPtr = std::make_shared<RtcpFeedbackCounter>();
    packetizerPtr->addToChain(feedbackCounterPtr);
    if (dropPercent > 0) {
        dropperPtr = std::make_shared<RtpPacketDropper>(dropPercent);
        packetizerPtr->addToChain(dropperPtr);
        LOGW(kTag, "测试开关：发送端随机丢 %.1f%% 的 RTP 包", dropPercent);
    }
    trackPtr->setMediaHandler(packetizerPtr);
    return true;
}

bool H264TrackSender::sendAccessUnit(const AccessUnit &accessUnit, const ParameterSets &parameterSets, int64_t ptsUs) {
    if (!trackPtr || !trackPtr->isOpen()) {
        return false;
    }
    if (!hasSentKeyFrame && !accessUnit.isKeyFrame) {
        ++skippedBeforeKeyFrameCount;
        return false;
    }

    // 拼成 Annex-B。关键帧前面要有 SPS/PPS：MPP 每个 IDR 都带，文件源一般也带；没带就补上
    static constexpr std::byte kStartCode[] = {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{1}};
    rtc::binary frame;
    auto appendNal = [&frame](const std::vector<uint8_t> &nal) {
        frame.insert(frame.end(), std::begin(kStartCode), std::end(kStartCode));
        const auto *nalBytes = reinterpret_cast<const std::byte *>(nal.data());
        frame.insert(frame.end(), nalBytes, nalBytes + nal.size());
    };
    bool hasSps = false;
    for (const auto &nal : accessUnit.nalUnits) {
        hasSps = hasSps || (!nal.empty() && (nal[0] & 0x1F) == 7);
    }
    if (accessUnit.isKeyFrame && !hasSps) {
        appendNal(parameterSets.sps);
        appendNal(parameterSets.pps);
    }
    for (const auto &nal : accessUnit.nalUnits) {
        appendNal(nal);
    }

    // RTP 时间戳 = 起始随机值 + ptsUs × 90000 / 1000000（packetizer 按 FrameInfo 的秒数自己换算）
    try {
        trackPtr->sendFrame(std::move(frame), rtc::FrameInfo(std::chrono::duration<double>(static_cast<double>(ptsUs) / 1e6)));
    } catch (const std::exception &error) {
        LOGW(kTag, "sendFrame 失败：%s", error.what());
        return false;
    }
    if (accessUnit.isKeyFrame && !hasSentKeyFrame) {
        LOGI(kTag, "第一个关键帧已发出（之前跳过了 %lld 帧 P 帧）", static_cast<long long>(skippedBeforeKeyFrameCount));
    }
    hasSentKeyFrame = true;
    ++sentFrameCount;
    for (const auto &nal : accessUnit.nalUnits) {
        sentBytes += static_cast<int64_t>(nal.size()) + 4;
    }
    return true;
}

RtcpFeedbackCounts H264TrackSender::getFeedbackCounts() const {
    return feedbackCounterPtr ? feedbackCounterPtr->getCounts() : RtcpFeedbackCounts{};
}
