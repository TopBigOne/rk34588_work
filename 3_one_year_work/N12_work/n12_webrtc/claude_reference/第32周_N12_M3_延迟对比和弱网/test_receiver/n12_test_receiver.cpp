// 测试用接收端：代替 Chrome 当 answer 方，用来在没有浏览器、没有人的情况下自动验证 n12_webrtc。
// 连 WebSocket 信令 → 收 offer → 自动生成 answer、收集完 candidate 后发回 → ICE + DTLS
// → DataChannel 每 200 ms 发 ping 算往返时间 → 视频 track（有的话）收 H.264，拼回 Annex-B 帧写文件
// → 每隔 --pli-interval-ms 发一次 PLI，记录多久后收到关键帧。
// → 第 32 周加：NackRequester 发现 RTP 序号跳了就发 NACK（libdatachannel 的接收端自己不发），统计重传补回来几个包。
// 用法：n12_test_receiver --url ws://127.0.0.1:8000 --seconds 10 [--output out.h264] [--pli-interval-ms 3000]
//                        [--min-pongs 5] [--min-frames 100]
// 退出码：0 = 连上了且达到 --min-* 的要求
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <map>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <rtc/rtc.hpp>

#include "common/log.h"
#include "common/time_utils.h"
#include "webrtc/sdp_text.h"

static const char *kTag = "TestReceiver";

struct ReceiverOptions {
    std::string url = "ws://127.0.0.1:8000";
    int seconds = 10;
    std::string outputPath;
    int pliIntervalMs = 0;
    int minPongCount = 0;
    int minFrameCount = 0;
    int minRecoveredCount = 0;
};

// 收方向最先看到原始 RTP（挂在处理链最后，收方向从后往前走）。做两件事：
// ① 序号跳了就发通用 NACK（RFC 4585 6.2.1；libdatachannel 的接收端自己不发）；
// ② 最小的重排缓冲（jitter buffer 的“排序”那一半）：缺包时把后面的包先压住，等重传补上或者等 300 ms 放弃，
//    再按序号顺序交给 depacketizer。不压的话，重传包晚到，depacketizer 会把一帧拆成两段交出来，解码就花了
class NackRequester final : public rtc::MediaHandler {
public:
    void incoming(rtc::message_vector &messages, const rtc::message_callback &send) override {
        rtc::message_vector releasedMessages;
        std::lock_guard<std::mutex> lock(mutex);
        const int64_t nowUs = getSteadyTimeUs();
        for (rtc::message_ptr &messagePtr : messages) {
            const auto *bytes = reinterpret_cast<const uint8_t *>(messagePtr->data());
            if (messagePtr->size() < 12 || (bytes[1] >= 192 && bytes[1] <= 223)) {
                releasedMessages.push_back(std::move(messagePtr)); // RTCP（包类型 192～223）直接放行
                continue;
            }
            const uint16_t sequenceNumber = static_cast<uint16_t>(bytes[2] << 8 | bytes[3]);
            mediaSsrc = static_cast<uint32_t>(bytes[8]) << 24 | bytes[9] << 16 | bytes[10] << 8 | bytes[11];
            // 16 位序号展开成 64 位（会回绕：65535 之后是 0）
            const int64_t extendedSequence =
                hasHighestSequence ? highestExtendedSequence + static_cast<int16_t>(sequenceNumber -
                                                                                    static_cast<uint16_t>(highestExtendedSequence))
                                   : sequenceNumber;
            if (!hasHighestSequence) {
                hasHighestSequence = true;
                highestExtendedSequence = extendedSequence - 1;
                nextReleaseSequence = extendedSequence;
            }
            if (extendedSequence < nextReleaseSequence || heldPackets.count(extendedSequence) > 0) {
                continue; // 太晚（已经放弃了）或重复
            }
            if (missingSinceUs.erase(extendedSequence) > 0) {
                ++recoveredCount;
            }
            heldPackets[extendedSequence] = std::move(messagePtr);
            if (extendedSequence > highestExtendedSequence) {
                std::vector<uint16_t> newlyMissing;
                for (int64_t missing = highestExtendedSequence + 1; missing < extendedSequence; ++missing) {
                    missingSinceUs[missing] = nowUs;
                    newlyMissing.push_back(static_cast<uint16_t>(missing));
                }
                highestExtendedSequence = extendedSequence;
                if (!newlyMissing.empty()) {
                    nackedCount += static_cast<int64_t>(newlyMissing.size());
                    send(buildNackPacket(mediaSsrc, newlyMissing));
                }
            }
        }
        // 按序号放行；最老的缺包等了 300 ms 还没来就放弃它（算真丢），跳过去
        while (true) {
            auto heldIterator = heldPackets.find(nextReleaseSequence);
            if (heldIterator != heldPackets.end()) {
                releasedMessages.push_back(std::move(heldIterator->second));
                heldPackets.erase(heldIterator);
                ++nextReleaseSequence;
                continue;
            }
            auto missingIterator = missingSinceUs.find(nextReleaseSequence);
            if (missingIterator != missingSinceUs.end() && nowUs - missingIterator->second > 300 * 1000) {
                missingSinceUs.erase(missingIterator);
                ++givenUpCount;
                ++nextReleaseSequence;
                continue;
            }
            break;
        }
        messages.swap(releasedMessages);
    }

    int64_t getNackedCount() const { std::lock_guard<std::mutex> lock(mutex); return nackedCount; }
    int64_t getRecoveredCount() const { std::lock_guard<std::mutex> lock(mutex); return recoveredCount; }
    int64_t getGivenUpCount() const { std::lock_guard<std::mutex> lock(mutex); return givenUpCount; }

private:
    static rtc::message_ptr buildNackPacket(uint32_t requestedMediaSsrc, const std::vector<uint16_t> &missing) {
        // 每项 4 字节：PID（丢的第一个序号）+ BLP（后面 16 个序号哪些也丢了）
        std::vector<uint8_t> items;
        size_t index = 0;
        while (index < missing.size()) {
            const uint16_t packetId = missing[index++];
            uint16_t lostBitmask = 0;
            while (index < missing.size() && static_cast<uint16_t>(missing[index] - packetId) <= 16) {
                lostBitmask |= static_cast<uint16_t>(1u << (static_cast<uint16_t>(missing[index] - packetId) - 1));
                ++index;
            }
            items.insert(items.end(), {static_cast<uint8_t>(packetId >> 8), static_cast<uint8_t>(packetId),
                                       static_cast<uint8_t>(lostBitmask >> 8), static_cast<uint8_t>(lostBitmask)});
        }
        const uint16_t lengthWords = static_cast<uint16_t>(2 + items.size() / 4);
        std::vector<uint8_t> packet = {0x81, 205, static_cast<uint8_t>(lengthWords >> 8), static_cast<uint8_t>(lengthWords),
                                       0, 0, 0, 1, // 发送方 SSRC：接收端随便填
                                       static_cast<uint8_t>(requestedMediaSsrc >> 24), static_cast<uint8_t>(requestedMediaSsrc >> 16),
                                       static_cast<uint8_t>(requestedMediaSsrc >> 8), static_cast<uint8_t>(requestedMediaSsrc)};
        packet.insert(packet.end(), items.begin(), items.end());
        const auto *packetBytes = reinterpret_cast<const std::byte *>(packet.data());
        return rtc::make_message(packetBytes, packetBytes + packet.size(), rtc::Message::Control);
    }

    mutable std::mutex mutex;
    bool hasHighestSequence = false;
    int64_t highestExtendedSequence = 0;
    int64_t nextReleaseSequence = 0;
    uint32_t mediaSsrc = 0;
    std::map<int64_t, rtc::message_ptr> heldPackets;
    std::map<int64_t, int64_t> missingSinceUs;
    int64_t nackedCount = 0;
    int64_t recoveredCount = 0;
    int64_t givenUpCount = 0;
};

struct ReceiverStats {
    std::mutex mutex;
    int64_t frameCount = 0;
    int64_t keyFrameCount = 0;
    int64_t receivedBytes = 0;
    int64_t pongCount = 0;
    double rttSumMs = 0;
    int64_t pliSentCount = 0;
    int64_t pliAnsweredCount = 0;     // 发了 PLI 之后收到了关键帧
    double pliToKeyFrameSumMs = 0;
    int64_t lastPliSentUs = 0;        // 0 = 没有在等关键帧
    uint32_t firstRtpTimestamp = 0;
    uint32_t lastRtpTimestamp = 0;
};

static bool parseOptions(int argc, char *argv[], ReceiverOptions &options) {
    for (int argIndex = 1; argIndex + 1 < argc; argIndex += 2) {
        const std::string name = argv[argIndex];
        const std::string value = argv[argIndex + 1];
        if (name == "--url") {
            options.url = value;
        } else if (name == "--seconds") {
            options.seconds = std::atoi(value.c_str());
        } else if (name == "--output") {
            options.outputPath = value;
        } else if (name == "--pli-interval-ms") {
            options.pliIntervalMs = std::atoi(value.c_str());
        } else if (name == "--min-pongs") {
            options.minPongCount = std::atoi(value.c_str());
        } else if (name == "--min-recovered") {
            options.minRecoveredCount = std::atoi(value.c_str());
        } else if (name == "--min-frames") {
            options.minFrameCount = std::atoi(value.c_str());
        } else {
            LOGE(kTag, "不认识的参数 %s", name.c_str());
            return false;
        }
    }
    return true;
}

// 帧里有没有 IDR（NAL type 5）。帧是 Annex-B（depacketizer 默认在每个 NAL 前加 00 00 00 01）
static bool containsIdrNal(const rtc::binary &frame) {
    for (size_t offset = 0; offset + 4 < frame.size(); ++offset) {
        if (frame[offset] == std::byte{0} && frame[offset + 1] == std::byte{0} && frame[offset + 2] == std::byte{1}) {
            if ((std::to_integer<int>(frame[offset + 3]) & 0x1F) == 5) {
                return true;
            }
        }
    }
    return false;
}

int main(int argc, char *argv[]) {
    ReceiverOptions options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }
    rtc::InitLogger(rtc::LogLevel::Warning);
    ReceiverStats stats;
    std::unique_ptr<FILE, int (*)(FILE *)> outputFilePtr(nullptr, &std::fclose);
    if (!options.outputPath.empty()) {
        outputFilePtr.reset(std::fopen(options.outputPath.c_str(), "wb"));
        if (!outputFilePtr) {
            LOGE(kTag, "打不开 %s", options.outputPath.c_str());
            return 2;
        }
    }

    std::mutex stateMutex;
    std::condition_variable stateCondition;
    bool isWebSocketOpen = false;
    std::string offerJson;
    std::atomic<bool> isConnected{false};
    std::atomic<bool> hasEverConnected{false};

    // 第 1 步 连信令
    auto webSocketPtr = std::make_shared<rtc::WebSocket>();
    webSocketPtr->onOpen([&] {
        std::lock_guard<std::mutex> lock(stateMutex);
        isWebSocketOpen = true;
        stateCondition.notify_all();
    });
    webSocketPtr->onMessage([&](rtc::message_variant message) {
        if (std::holds_alternative<std::string>(message)) {
            std::lock_guard<std::mutex> lock(stateMutex);
            offerJson = std::get<std::string>(message);
            stateCondition.notify_all();
        }
    });
    webSocketPtr->onError([](const std::string &error) { LOGE(kTag, "WebSocket：%s", error.c_str()); });
    webSocketPtr->open(options.url);
    SessionDescriptionText remoteOffer;
    {
        std::unique_lock<std::mutex> lock(stateMutex);
        if (!stateCondition.wait_for(lock, std::chrono::seconds(10), [&] { return !offerJson.empty(); }) ||
            !parseDescriptionFromJsonLine(offerJson, remoteOffer)) {
            LOGE(kTag, "10 秒内没收到 offer（WebSocket %s）", isWebSocketOpen ? "已连上" : "没连上");
            return 1;
        }
    }
    LOGI(kTag, "收到 offer：%zu 字节，%d 个 candidate", remoteOffer.sdp.size(), countSdpCandidateLines(remoteOffer.sdp));

    // 第 2 步 建 PeerConnection（自动协商：设置 offer 后库自己生成 answer）
    rtc::Configuration receiverConfig;
    if (const char *bindAddress = std::getenv("N12_ICE_BIND_ADDRESS")) {
        receiverConfig.bindAddress = bindAddress; // 板上回环自测
    }
    auto peerConnectionPtr = std::make_shared<rtc::PeerConnection>(receiverConfig);
    std::shared_ptr<rtc::Track> videoTrackPtr;
    std::shared_ptr<rtc::DataChannel> dataChannelPtr;
    auto nackRequesterPtr = std::make_shared<NackRequester>();
    std::weak_ptr<rtc::PeerConnection> weakPeerConnectionPtr = peerConnectionPtr;

    peerConnectionPtr->onStateChange([&](rtc::PeerConnection::State newState) {
        LOGI(kTag, "PeerConnection state: %d", static_cast<int>(newState));
        isConnected = newState == rtc::PeerConnection::State::Connected;
        if (isConnected) {
            hasEverConnected = true;
        }
    });
    peerConnectionPtr->onGatheringStateChange([&, weakPeerConnectionPtr](rtc::PeerConnection::GatheringState newState) {
        auto pcPtr = weakPeerConnectionPtr.lock();
        if (newState != rtc::PeerConnection::GatheringState::Complete || !pcPtr) {
            return;
        }
        const auto localDescription = pcPtr->localDescription();
        if (localDescription) {
            const SessionDescriptionText answer{localDescription->typeString(), std::string(*localDescription)};
            webSocketPtr->send(convertDescriptionToJsonLine(answer));
            LOGI(kTag, "answer 已发回（%d 个 candidate）", countSdpCandidateLines(answer.sdp));
        }
    });
    peerConnectionPtr->onDataChannel([&](std::shared_ptr<rtc::DataChannel> incomingChannelPtr) {
        LOGI(kTag, "对方建了 DataChannel：%s", incomingChannelPtr->label().c_str());
        incomingChannelPtr->onMessage([&](rtc::message_variant message) {
            if (!std::holds_alternative<std::string>(message)) {
                return;
            }
            const std::string &text = std::get<std::string>(message);
            if (text.rfind("pong:", 0) == 0) {
                const double sentUs = std::atof(text.c_str() + 5);
                std::lock_guard<std::mutex> lock(stats.mutex);
                ++stats.pongCount;
                stats.rttSumMs += (static_cast<double>(getSteadyTimeUs()) - sentUs) / 1000.0;
            } else {
                LOGI(kTag, "DataChannel 收到：%s", text.c_str());
            }
        });
        dataChannelPtr = incomingChannelPtr;
    });
    peerConnectionPtr->onTrack([&](std::shared_ptr<rtc::Track> incomingTrackPtr) {
        LOGI(kTag, "对方加了 track：mid=%s", incomingTrackPtr->mid().c_str());
        // 收方向的处理链：RTP → 拼回一帧 Annex-B；RtcpReceivingSession 发接收报告（RR），也负责发 PLI
        auto depacketizerPtr = std::make_shared<rtc::H264RtpDepacketizer>();
        depacketizerPtr->addToChain(std::make_shared<rtc::RtcpReceivingSession>());
        depacketizerPtr->addToChain(nackRequesterPtr);
        incomingTrackPtr->setMediaHandler(depacketizerPtr);
        incomingTrackPtr->onFrame([&](rtc::binary frame, rtc::FrameInfo frameInfo) {
            const bool isKeyFrame = containsIdrNal(frame);
            std::lock_guard<std::mutex> lock(stats.mutex);
            if (stats.frameCount == 0) {
                stats.firstRtpTimestamp = frameInfo.timestamp;
                LOGI(kTag, "第一帧：%zu 字节，%s", frame.size(), isKeyFrame ? "关键帧" : "不是关键帧");
            }
            stats.lastRtpTimestamp = frameInfo.timestamp;
            ++stats.frameCount;
            stats.receivedBytes += static_cast<int64_t>(frame.size());
            if (isKeyFrame) {
                ++stats.keyFrameCount;
                if (stats.lastPliSentUs != 0) {
                    stats.pliToKeyFrameSumMs += static_cast<double>(getSteadyTimeUs() - stats.lastPliSentUs) / 1000.0;
                    ++stats.pliAnsweredCount;
                    stats.lastPliSentUs = 0;
                }
            }
            if (outputFilePtr) {
                std::fwrite(frame.data(), 1, frame.size(), outputFilePtr.get());
            }
        });
        videoTrackPtr = incomingTrackPtr;
    });

    try {
        peerConnectionPtr->setRemoteDescription(rtc::Description(remoteOffer.sdp, remoteOffer.type));
    } catch (const std::exception &error) {
        LOGE(kTag, "setRemoteDescription 失败：%s", error.what());
        return 1;
    }

    // 第 3 步 跑 seconds 秒：发 ping、按间隔发 PLI、每秒打一行统计
    const int64_t startUs = getSteadyTimeUs();
    int64_t lastPingUs = 0;
    int64_t lastPliUs = startUs;
    int64_t lastPrintUs = startUs;
    while (getSteadyTimeUs() - startUs < int64_t{options.seconds} * 1000000) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const int64_t nowUs = getSteadyTimeUs();
        if (dataChannelPtr && dataChannelPtr->isOpen() && nowUs - lastPingUs >= 200000) {
            dataChannelPtr->send("ping:" + std::to_string(nowUs));
            lastPingUs = nowUs;
        }
        if (options.pliIntervalMs > 0 && videoTrackPtr && isConnected &&
            nowUs - lastPliUs >= int64_t{options.pliIntervalMs} * 1000) {
            if (videoTrackPtr->requestKeyframe()) {
                std::lock_guard<std::mutex> lock(stats.mutex);
                ++stats.pliSentCount;
                stats.lastPliSentUs = nowUs;
            }
            lastPliUs = nowUs;
        }
        if (nowUs - lastPrintUs >= 1000000) {
            std::lock_guard<std::mutex> lock(stats.mutex);
            LOGI(kTag, "帧 %lld（关键帧 %lld），%.1f KB，pong %lld，PLI 发 %lld / 有回应 %lld",
                 static_cast<long long>(stats.frameCount), static_cast<long long>(stats.keyFrameCount),
                 static_cast<double>(stats.receivedBytes) / 1024.0, static_cast<long long>(stats.pongCount),
                 static_cast<long long>(stats.pliSentCount), static_cast<long long>(stats.pliAnsweredCount));
            lastPrintUs = nowUs;
        }
    }

    // 第 4 步 汇总，判断是否通过
    bool isPassed = hasEverConnected.load();
    {
        std::lock_guard<std::mutex> lock(stats.mutex);
        const double averageRttMs = stats.pongCount > 0 ? stats.rttSumMs / static_cast<double>(stats.pongCount) : 0;
        const double averagePliMs =
            stats.pliAnsweredCount > 0 ? stats.pliToKeyFrameSumMs / static_cast<double>(stats.pliAnsweredCount) : 0;
        const double rtpSpanSeconds = static_cast<double>(stats.lastRtpTimestamp - stats.firstRtpTimestamp) / 90000.0;
        std::printf("RESULT connected=%d pongs=%lld avg_rtt_ms=%.2f frames=%lld key_frames=%lld bytes=%lld "
                    "rtp_span_s=%.3f pli_sent=%lld pli_answered=%lld avg_pli_to_key_ms=%.1f nacked=%lld recovered=%lld given_up=%lld\n",
                    hasEverConnected.load() ? 1 : 0, static_cast<long long>(stats.pongCount), averageRttMs,
                    static_cast<long long>(stats.frameCount), static_cast<long long>(stats.keyFrameCount),
                    static_cast<long long>(stats.receivedBytes), rtpSpanSeconds,
                    static_cast<long long>(stats.pliSentCount), static_cast<long long>(stats.pliAnsweredCount),
                    averagePliMs, static_cast<long long>(nackRequesterPtr->getNackedCount()),
                    static_cast<long long>(nackRequesterPtr->getRecoveredCount()),
                    static_cast<long long>(nackRequesterPtr->getGivenUpCount()));
        std::fflush(stdout);
        isPassed = isPassed && stats.pongCount >= options.minPongCount && stats.frameCount >= options.minFrameCount &&
                   nackRequesterPtr->getRecoveredCount() >= options.minRecoveredCount;
    }

    if (dataChannelPtr) {
        dataChannelPtr->resetCallbacks();
    }
    if (videoTrackPtr) {
        videoTrackPtr->resetCallbacks();
    }
    peerConnectionPtr->resetCallbacks();
    peerConnectionPtr->close();
    webSocketPtr->resetCallbacks();
    webSocketPtr->close();
    rtc::Cleanup();
    return isPassed ? 0 : 1;
}
