#include "app/probe_rtsp_channels.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "common/log.h"
#include "common/time_utils.h"
#include "source/ffmpeg_frame_source.h"

static const char *const kTag = "Probe";
static constexpr int kPrintIntervalSeconds = 5;

namespace {

// 一路的计数：接收线程写，主线程每 5 秒读一次，所以都用 atomic
struct ProbeChannel {
    int channelIndex = 0;
    std::string url;
    std::thread receiveThread;
    std::atomic<int64_t> frameCount{0};
    std::atomic<int64_t> keyFrameCount{0};
    std::atomic<int64_t> receivedBytes{0};
    std::atomic<int> reconnectCount{0};
    std::atomic<bool> isConnected{false};
    std::mutex streamTextMutex;
    std::string streamText; // “H.264 1920x1080”，连上之后才有
};

class StopSignal {
public:
    void requestStop() {
        std::lock_guard<std::mutex> lock(mutex);
        isStopRequested = true;
        stopRequested.notify_all();
    }
    bool isStopped() {
        std::lock_guard<std::mutex> lock(mutex);
        return isStopRequested;
    }
    // 睡 durationMs，中途被 requestStop 叫醒就提前返回；返回 true = 该停了
    bool sleepUnlessStopped(int durationMs) {
        std::unique_lock<std::mutex> lock(mutex);
        return stopRequested.wait_for(lock, std::chrono::milliseconds(durationMs), [this] { return isStopRequested; });
    }

private:
    std::mutex mutex;
    std::condition_variable stopRequested;
    bool isStopRequested = false;
};

const char *describeReceiveResult(ReceiveResult receiveResult) {
    switch (receiveResult) {
        case ReceiveResult::FrameReady:
            return "FrameReady";
        case ReceiveResult::StreamEnded:
            return "StreamEnded";
        case ReceiveResult::Timeout:
            return "Timeout";
        case ReceiveResult::Error:
            return "Error";
    }
    return "?";
}

void receiveUntilStopped(ProbeChannel &channel, StopSignal &stopSignal, int reconnectIntervalMs) {
    const std::string logName = "ch" + std::to_string(channel.channelIndex);
    while (!stopSignal.isStopped()) {
        // 第 1 步 连接（RTSP 握手 + find_stream_info）
        FfmpegFrameSource source;
        const double openStartMs = getNowMs();
        if (!source.open(channel.url, 30)) {
            LOGW(kTag, "%s 连不上（%.0f ms），%d ms 后重试", logName.c_str(), getNowMs() - openStartMs,
                 reconnectIntervalMs);
            if (stopSignal.sleepUnlessStopped(reconnectIntervalMs)) {
                break;
            }
            continue;
        }
        const StreamInfo &streamInfo = source.getStreamInfo();
        {
            std::lock_guard<std::mutex> lock(channel.streamTextMutex);
            channel.streamText = std::string(streamInfo.codec == VideoCodec::H265 ? "H.265" : "H.264") + " " +
                                 std::to_string(streamInfo.width) + "x" + std::to_string(streamInfo.height);
        }
        channel.isConnected = true;
        LOGI(kTag, "%s 连上了（%.0f ms）：%s", logName.c_str(), getNowMs() - openStartMs, channel.url.c_str());

        // 第 2 步 收帧，直到出错或者要停
        double lastFrameMs = getNowMs();
        bool hasSeenFirstFrame = false;
        while (!stopSignal.isStopped()) {
            EncodedFrame frame;
            const ReceiveResult receiveResult = source.receiveNextFrame(frame);
            if (receiveResult != ReceiveResult::FrameReady) {
                // “多久才发现”：最后一帧到现在。stimeout 是 5 秒（ffmpeg_frame_source.cpp），推断 Timeout 大约 5 秒后才回来
                LOGW(kTag, "%s 断了：%s，距离最后一帧 %.0f ms", logName.c_str(), describeReceiveResult(receiveResult),
                     getNowMs() - lastFrameMs);
                break;
            }
            if (!hasSeenFirstFrame) {
                hasSeenFirstFrame = true;
                LOGI(kTag, "%s 第一帧：%s，%zu 字节", logName.c_str(), frame.isKeyFrame ? "关键帧" : "不是关键帧",
                     frame.annexBData.size());
            }
            lastFrameMs = getNowMs();
            channel.frameCount++;
            channel.receivedBytes += static_cast<int64_t>(frame.annexBData.size());
            if (frame.isKeyFrame) {
                channel.keyFrameCount++;
            }
        }
        channel.isConnected = false;
        source.close();
        if (stopSignal.isStopped()) {
            break;
        }
        channel.reconnectCount++;
        if (stopSignal.sleepUnlessStopped(reconnectIntervalMs)) {
            break;
        }
    }
}

} // namespace

int runProbeRtspChannels(const std::vector<std::string> &urls, int durationSeconds, int reconnectIntervalMs) {
    if (urls.empty() || durationSeconds <= 0) {
        LOGE(kTag, "用法：probe <秒数> <url> [url...]");
        return 1;
    }
    StopSignal stopSignal;
    std::vector<std::unique_ptr<ProbeChannel>> channelPtrs;
    for (size_t urlIndex = 0; urlIndex < urls.size(); urlIndex++) {
        auto channelPtr = std::make_unique<ProbeChannel>();
        channelPtr->channelIndex = static_cast<int>(urlIndex);
        channelPtr->url = urls[urlIndex];
        channelPtrs.push_back(std::move(channelPtr));
    }
    for (std::unique_ptr<ProbeChannel> &channelPtr : channelPtrs) {
        ProbeChannel &channel = *channelPtr;
        channel.receiveThread = std::thread([&channel, &stopSignal, reconnectIntervalMs] {
            receiveUntilStopped(channel, stopSignal, reconnectIntervalMs);
        });
    }

    // 每 5 秒打印一次：这 5 秒的帧率、码率，以及累计数
    std::vector<int64_t> lastFrameCounts(channelPtrs.size(), 0);
    std::vector<int64_t> lastReceivedBytes(channelPtrs.size(), 0);
    for (int elapsedSeconds = kPrintIntervalSeconds; elapsedSeconds <= durationSeconds;
         elapsedSeconds += kPrintIntervalSeconds) {
        std::this_thread::sleep_for(std::chrono::seconds(kPrintIntervalSeconds));
        LOGI(kTag, "---- 第 %d 秒 ----", elapsedSeconds);
        for (size_t channelIndex = 0; channelIndex < channelPtrs.size(); channelIndex++) {
            ProbeChannel &channel = *channelPtrs[channelIndex];
            const int64_t frameCount = channel.frameCount.load();
            const int64_t receivedBytes = channel.receivedBytes.load();
            std::string streamText;
            {
                std::lock_guard<std::mutex> lock(channel.streamTextMutex);
                streamText = channel.streamText;
            }
            LOGI(kTag, "ch%zu %-16s %s  %5.1f fps  %6.0f kbit/s  累计 %lld 帧（关键帧 %lld）  重连 %d 次", channelIndex,
                 streamText.empty() ? "(未连上)" : streamText.c_str(), channel.isConnected ? "在线" : "断开",
                 (frameCount - lastFrameCounts[channelIndex]) / static_cast<double>(kPrintIntervalSeconds),
                 (receivedBytes - lastReceivedBytes[channelIndex]) * 8.0 / 1000.0 / kPrintIntervalSeconds,
                 static_cast<long long>(frameCount), static_cast<long long>(channel.keyFrameCount.load()),
                 channel.reconnectCount.load());
            lastFrameCounts[channelIndex] = frameCount;
            lastReceivedBytes[channelIndex] = receivedBytes;
        }
    }

    // 停：正在 av_read_frame 里等的线程要等到下一帧或者 stimeout（5 秒）才回来
    const double stopStartMs = getNowMs();
    stopSignal.requestStop();
    for (std::unique_ptr<ProbeChannel> &channelPtr : channelPtrs) {
        channelPtr->receiveThread.join();
    }
    LOGI(kTag, "全部线程退出，用了 %.0f ms", getNowMs() - stopStartMs);
    return 0;
}
