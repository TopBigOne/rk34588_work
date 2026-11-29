#include "webrtc/rtp_packet_dropper.h"

bool isRtcpPacket(const uint8_t *data, size_t sizeBytes) {
    return sizeBytes >= 2 && data[1] >= 192 && data[1] <= 223;
}

RtpPacketDropper::RtpPacketDropper(double requestedDropPercent) : dropPercent(requestedDropPercent) {}

void RtpPacketDropper::outgoing(rtc::message_vector &messages, [[maybe_unused]] const rtc::message_callback &send) {
    if (dropPercent <= 0) {
        passedCount += static_cast<int64_t>(messages.size());
        return;
    }
    std::uniform_real_distribution<double> percentDistribution(0.0, 100.0);
    rtc::message_vector keptMessages;
    keptMessages.reserve(messages.size());
    std::lock_guard<std::mutex> lock(randomMutex);
    for (rtc::message_ptr &messagePtr : messages) {
        const auto *bytes = reinterpret_cast<const uint8_t *>(messagePtr->data());
        if (!isRtcpPacket(bytes, messagePtr->size()) && percentDistribution(randomEngine) < dropPercent) {
            ++droppedCount;
            continue;
        }
        ++passedCount;
        keptMessages.push_back(std::move(messagePtr));
    }
    messages.swap(keptMessages);
}
