// 测试用接收端：代替 Chrome 当 answer 方，用来在没有浏览器、没有人的情况下自动验证 n12_webrtc。
// 连 WebSocket 信令 → 收 offer → 自动生成 answer、收集完 candidate 后发回 → ICE + DTLS
// → DataChannel 每 200 ms 发 ping 算往返时间 → 视频 track（有的话）收 H.264，拼回 Annex-B 帧写文件
// → 每隔 --pli-interval-ms 发一次 PLI，记录多久后收到关键帧。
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
                    "rtp_span_s=%.3f pli_sent=%lld pli_answered=%lld avg_pli_to_key_ms=%.1f\n",
                    hasEverConnected.load() ? 1 : 0, static_cast<long long>(stats.pongCount), averageRttMs,
                    static_cast<long long>(stats.frameCount), static_cast<long long>(stats.keyFrameCount),
                    static_cast<long long>(stats.receivedBytes), rtpSpanSeconds,
                    static_cast<long long>(stats.pliSentCount), static_cast<long long>(stats.pliAnsweredCount),
                    averagePliMs);
        std::fflush(stdout);
        isPassed = isPassed && stats.pongCount >= options.minPongCount && stats.frameCount >= options.minFrameCount;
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
