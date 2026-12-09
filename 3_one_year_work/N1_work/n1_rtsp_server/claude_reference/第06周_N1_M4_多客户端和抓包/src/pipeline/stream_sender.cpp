#include "pipeline/stream_sender.h"

#include <random>
#include <vector>

#include "app/app_config.h"
#include "common/frame_pacer.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "rtp/interleaved_frame.h"
#include "rtp/rtp_packetizer.h"

static const char *const kTag = "StreamSender";

StreamSender::StreamSender(VideoCodec requestedCodec, const FaultInjectionConfig &requestedFaultInjection)
    : codec(requestedCodec), faultInjection(requestedFaultInjection) {
    // RFC 3550 第 5.1 节：初始序号、初始时间戳建议用随机数（防止被猜到，也让多路流互不相同）
    std::random_device randomDevice;
    ssrc = randomDevice();
    initialSequenceNumber = faultInjection.initialSequenceNumber >= 0
                                ? static_cast<uint16_t>(faultInjection.initialSequenceNumber)
                                : static_cast<uint16_t>(randomDevice());
    initialRtpTimestamp = randomDevice();
}

StreamSender::~StreamSender() {
    stop();
}

bool StreamSender::start(AccessUnitSource &requestedSource, uint8_t requestedRtpChannel,
                         SendBytesFunction requestedSendBytes, StreamEndFunction requestedOnStreamEnd) {
    if (sendThread.joinable()) {
        return false; // 已经在发了
    }
    source = &requestedSource;
    rtpChannel = requestedRtpChannel;
    sendBytes = std::move(requestedSendBytes);
    onStreamEnd = std::move(requestedOnStreamEnd);
    isStopRequested = false;
    sendThread = std::thread(&StreamSender::runSendLoop, this);
    return true;
}

void StreamSender::stop() {
    isStopRequested = true;
    if (source != nullptr) {
        source->interruptRead(); // M4：发送线程可能阻塞在自己的队列上，唤醒它
    }
    if (sendThread.joinable()) {
        sendThread.join();
    }
}

uint16_t StreamSender::getInitialSequenceNumber() const {
    return initialSequenceNumber;
}

uint32_t StreamSender::getInitialRtpTimestamp() const {
    return initialRtpTimestamp;
}

void StreamSender::runSendLoop() {
    const bool isLive = source->isLiveSource();
    LOGI(kTag, "开始发送（%s，%s）：SSRC=%08X，初始 seq=%u，初始时间戳=%u", getVideoCodecName(codec),
         isLive ? "实时源，不节流" : "文件源，按帧率节流", ssrc, initialSequenceNumber, initialRtpTimestamp);
    // 实时源：让编码器下一帧出 IDR，客户端不用等一个 GOP
    source->requestKeyFrame();

    RtpPacketizer packetizer(codec, kPayloadType, ssrc, initialSequenceNumber, kMaxRtpPayloadBytes);
    packetizer.setShouldOmitFuEndBit(faultInjection.shouldOmitFuEndBit);
    int64_t builtPacketCount = 0;   // 打出来的包（含故障注入故意不发的）
    int64_t droppedPacketCount = 0; // 故障注入故意不发的包
    FramePacer pacer;
    pacer.start();
    const double startTimeMs = getNowMs();
    std::vector<std::vector<uint8_t>> rtpPackets;
    std::vector<uint8_t> interleavedBytes;
    AccessUnit accessUnit;
    int64_t sentFrameCount = 0;
    int64_t skippedFrameCount = 0;     // 实时源开头、第一个关键帧之前丢掉的帧
    int64_t firstCaptureTimeUs = -1;   // 实时源第一帧的采集时刻，时间戳从这里算起
    int64_t captureToSentSumUs = 0;    // 实时源：每帧“采集 → 发出”耗时之和（每 300 帧清零）
    SourceReadResult readResult = SourceReadResult::Ok;

    while (!isStopRequested) {
        // 第 1 步 读一帧。摄像头源阻塞到这一帧编完
        readResult = source->readNextAccessUnit(accessUnit);
        if (readResult != SourceReadResult::Ok) {
            break;
        }
        // 解码器必须从关键帧开始：实时源请求了 IDR，一般第一帧就是；保险起见前面的非关键帧丢掉
        if (sentFrameCount == 0 && !accessUnit.isKeyFrame) {
            ++skippedFrameCount;
            continue;
        }

        // 第 2 步 时间戳（90 kHz）。uint32_t 加法溢出自动回绕，正好符合 RTP 时间戳的回绕
        uint32_t rtpTimestamp;
        if (isLive) {
            if (firstCaptureTimeUs < 0) {
                firstCaptureTimeUs = accessUnit.captureTimeUs;
            }
            const int64_t elapsedUs = accessUnit.captureTimeUs - firstCaptureTimeUs;
            // 微秒 → 90 kHz，四舍五入：M4 文件源的采集时刻是按 30 fps 补的，四舍五入后相邻帧正好差 3000
            rtpTimestamp = initialRtpTimestamp +
                           static_cast<uint32_t>((elapsedUs * kRtpClockRateHz + 500000) / 1000000);
        } else {
            // 文件源：第 k 帧在 k / 30 秒时发
            pacer.sleepUntilFrame(sentFrameCount, kFramesPerSecond);
            rtpTimestamp = initialRtpTimestamp + static_cast<uint32_t>(sentFrameCount * kRtpTimestampStepPerFrame);
        }

        if (faultInjection.timestampJumpAtFrameIndex >= 0 && sentFrameCount >= faultInjection.timestampJumpAtFrameIndex) {
            rtpTimestamp += kRtpClockRateHz; // 故障注入：时间戳突然跳 1 秒
        }

        // 第 3 步 打包：同一帧的所有 NAL 用同一个时间戳，最后一个 NAL 的最后一个包 M=1
        rtpPackets.clear();
        for (size_t nalIndex = 0; nalIndex < accessUnit.nalUnits.size(); ++nalIndex) {
            const std::vector<uint8_t> &nal = accessUnit.nalUnits[nalIndex];
            const bool isLastNalOfFrame = nalIndex + 1 == accessUnit.nalUnits.size();
            packetizer.packetizeNal(nal.data(), nal.size(), rtpTimestamp, isLastNalOfFrame, rtpPackets);
        }

        // 第 4 步 一帧的所有包加上 interleaved 头拼成一块，一次发出（少几次 send 和加锁）
        interleavedBytes.clear();
        for (const std::vector<uint8_t> &rtpPacket : rtpPackets) {
            ++builtPacketCount;
            // 故障注入：每 N 个包不发 1 个，seq 已经分配掉了，接收端会看到 seq 跳了一个
            if (faultInjection.dropEveryNthPacket > 0 && builtPacketCount % faultInjection.dropEveryNthPacket == 0) {
                ++droppedPacketCount;
                continue;
            }
            appendInterleavedFrame(rtpChannel, rtpPacket.data(), rtpPacket.size(), interleavedBytes);
        }
        if (!sendBytes(interleavedBytes.data(), interleavedBytes.size())) {
            LOGW(kTag, "发送失败（客户端断开了？），停止发送");
            return;
        }
        ++sentFrameCount;
        if (isLive) {
            captureToSentSumUs += getNowUs() - accessUnit.captureTimeUs;
        }
        if (sentFrameCount % 300 == 0) {
            LOGI(kTag, "已发 %lld 帧，%lld 个 RTP 包（FU 分片 %lld 个），用时 %.1f 秒",
                 static_cast<long long>(sentFrameCount), static_cast<long long>(packetizer.getPacketCount()),
                 static_cast<long long>(packetizer.getFuPacketCount()), (getNowMs() - startTimeMs) / 1000.0);
            if (droppedPacketCount > 0) {
                LOGW(kTag, "故障注入：已丢 %lld 个包", static_cast<long long>(droppedPacketCount));
            }
            if (isLive) {
                // 服务端这一段：dequeue → 编码 → 打包 → send 返回（拷进内核发送缓冲区）
                LOGI(kTag, "最近 300 帧“采集 → 发出”平均 %.1f ms", captureToSentSumUs / 300 / 1000.0);
                captureToSentSumUs = 0;
            }
        }
    }

    LOGI(kTag, "发送结束：%lld 帧（开头丢掉非关键帧 %lld 个），%lld 个 RTP 包（FU 分片 %lld 个），总用时 %.2f 秒%s",
         static_cast<long long>(sentFrameCount), static_cast<long long>(skippedFrameCount),
         static_cast<long long>(packetizer.getPacketCount()), static_cast<long long>(packetizer.getFuPacketCount()),
         (getNowMs() - startTimeMs) / 1000.0,
         isStopRequested ? "（被 stop 打断）" : (readResult == SourceReadResult::Error ? "（读源出错）" : ""));
    if (droppedPacketCount > 0) {
        LOGW(kTag, "故障注入：一共丢了 %lld 个包", static_cast<long long>(droppedPacketCount));
    }
    if (!isStopRequested && onStreamEnd) {
        onStreamEnd();
    }
}
