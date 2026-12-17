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

StreamSender::StreamSender(VideoCodec requestedCodec) : codec(requestedCodec) {
    // RFC 3550 第 5.1 节：初始序号、初始时间戳建议用随机数（防止被猜到，也让多路流互不相同）。
    // std::random_device 每调用一次返回一个 32 位随机数（来自系统随机源）；序号只有 16 位，截掉高 16 位
    std::random_device randomDevice;
    ssrc = randomDevice();
    initialSequenceNumber = static_cast<uint16_t>(randomDevice());
    initialRtpTimestamp = randomDevice();
}

// 以下几个函数的说明见 stream_sender.h
StreamSender::~StreamSender() { stop(); }

bool StreamSender::start(AccessUnitSource &requestedSource, uint8_t requestedRtpChannel,
                         SendBytesFunction requestedSendBytes, StreamEndFunction requestedOnStreamEnd) {
    if (sendThread.joinable()) {
        return false; // 已经在发了
    }
    // 回调用 std::move 存起来：std::function 里可能捕获了东西，移动比拷贝省
    // std::thread(成员函数地址, this)：新线程里执行 this->runSendLoop()，构造完线程就开始跑
    source = &requestedSource; // 存地址：引用不能当成员后再改指向，指针可以
    rtpChannel = requestedRtpChannel;
    sendBytes = std::move(requestedSendBytes);
    onStreamEnd = std::move(requestedOnStreamEnd);
    isStopRequested = false;
    sendThread = std::thread(&StreamSender::runSendLoop, this);
    return true;
}

void StreamSender::stop() {
    isStopRequested = true; // 发送线程每帧开头检查它
    // join：阻塞等线程函数返回。joinable() == false 表示没起过线程或已经 join 过，再 join 会抛异常
    if (sendThread.joinable()) {
        sendThread.join();
    }
}

uint16_t StreamSender::getInitialSequenceNumber() const { return initialSequenceNumber; }

uint32_t StreamSender::getInitialRtpTimestamp() const { return initialRtpTimestamp; }

void StreamSender::runSendLoop() {
    const bool isLive = source->isLiveSource();
    LOGI(kTag, "开始发送（%s，%s）：SSRC=%08X，初始 seq=%u，初始时间戳=%u", getVideoCodecName(codec),
         isLive ? "实时源，不节流" : "文件源，按帧率节流", ssrc, initialSequenceNumber, initialRtpTimestamp);
    // 实时源：让编码器下一帧就出 IDR，客户端不用干等一个 GOP（摄像头 GOP 60 帧 = 2 秒）。文件源什么都不做
    source->requestKeyFrame();

    RtpPacketizer packetizer(codec, kPayloadType, ssrc, initialSequenceNumber, kMaxRtpPayloadBytes);
    FramePacer pacer;
    pacer.start();
    const double startTimeMs = getNowMs();
    std::vector<std::vector<uint8_t>> rtpPackets;
    std::vector<uint8_t> interleavedBytes;
    AccessUnit accessUnit; // 每次循环由 readNextAccessUnit 整个覆盖
    int64_t sentFrameCount = 0;
    int64_t skippedFrameCount = 0; // 开头、第一个关键帧之前丢掉的帧
    int64_t firstCaptureTimeUs = -1; // 实时源第一帧的采集时刻（微秒），时间戳从这里算起；-1 = 还没发过帧
    int64_t captureToSentSumUs = 0; // 实时源：每帧“采集 → 发出”耗时之和（每 300 帧清零）
    SourceReadResult readResult = SourceReadResult::Ok;

    //   要点：① source->readNextAccessUnit(accessUnit)，结果存进 readResult，不是 Ok 就 break；
    //         ② sentFrameCount == 0 且不是关键帧：skippedFrameCount +1，continue；
    //         ③ 实时源（isLive）：时间戳 = initialRtpTimestamp + (这一帧采集时刻 - 第一帧采集时刻) 换算成 90
    //         kHz，不节流；
    //            文件源：pacer.sleepUntilFrame 节流，时间戳 = initialRtpTimestamp + sentFrameCount × 3000
    while (!isStopRequested) {
        // step 1: 第一帧，摄像头源阻塞到这一帧编解完
        readResult = source->readNextAccessUnit(accessUnit);
        if (readResult != SourceReadResult::Ok) {
            break;
        }
        // 解码器必须关键帧开始：实时请求IDR，一般第一帧就是，保险起见前面的非关键字丢掉
        if (sentFrameCount == 0 && !accessUnit.isKeyFrame) {
            ++skippedFrameCount;
            continue;
        }
        // step 2: 时间戳（90kHz），uint32_t 加法溢出回绕，正好符合RTP时间戳
        uint32_t rtpTimestamp;
        if (isLive) {
            if (firstCaptureTimeUs < 0) {
                firstCaptureTimeUs = accessUnit.captureTimeUs;
            }
            const int64_t elapsedUs = accessUnit.captureTimeUs - firstCaptureTimeUs;
            // todo 90000 这个视频时间戳算法，其实我一直不理解
            rtpTimestamp = initialRtpTimestamp + static_cast<uint32_t>(elapsedUs * kRtpClockRateHz / 1000000);
        } else {
            pacer.sleepUntilFrame(sentFrameCount, kFramesPerSecond);
            rtpTimestamp = initialRtpTimestamp + static_cast<uint32_t>(sentFrameCount * kRtpTimestampStepPerFrame);
        }

        // 第 3 步 打包：同一帧的所有 NAL 用同一个时间戳。
        //   时间戳的意思是“这一帧该在什么时刻显示”，单位 1/90000 秒。
        //   只有这一帧最后一个 NAL 的最后一个包 M=1，接收端看到 M=1 就把攒好的包拼成一帧送去解码
        rtpPackets.clear();
        for (size_t nalIndex = 0; nalIndex < accessUnit.nalUnits.size(); ++nalIndex) {
            const std::vector<uint8_t> &nal = accessUnit.nalUnits[nalIndex];
            const bool isLastNalOfFrame = nalIndex + 1 == accessUnit.nalUnits.size();
            packetizer.packetizeNal(nal.data(), nal.size(), rtpTimestamp, isLastNalOfFrame, rtpPackets);
        }

        // 第 4 步 一帧的所有包加上 interleaved 头拼成一块，一次发出（少几次 send 和加锁）。
        //   每个包前面的 '$' 头告诉接收端“后面是通道几的二进制数据，有多长”，接收端才能在 TCP 字节流里切出一个个 RTP 包
        interleavedBytes.clear();
        for (const std::vector<uint8_t> &rtpPacket: rtpPackets) {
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
            if (isLive) {
                // 服务端这一段的耗时：dequeue → 编码 → 打包 → send 返回（拷进内核发送缓冲区）。
                // 端到端延迟还要加上：曝光和 ISP、网络、客户端缓冲和解码、显示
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
    if (!isStopRequested && onStreamEnd) {
        onStreamEnd();
    }
}
