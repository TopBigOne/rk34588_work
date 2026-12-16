#include "pipeline/stream_sender.h"

#include <random>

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
StreamSender::~StreamSender() {
    stop();
}

bool StreamSender::start(const std::vector<AccessUnit> &requestedAccessUnits, uint8_t requestedRtpChannel,
                         SendBytesFunction requestedSendBytes, StreamEndFunction requestedOnStreamEnd) {
    if (sendThread.joinable()) {
        return false; // 已经在发了
    }
    // 回调用 std::move 存起来：std::function 里可能捕获了东西，移动比拷贝省
    // std::thread(成员函数地址, this)：新线程里执行 this->runSendLoop()，构造完线程就开始跑
    accessUnits = &requestedAccessUnits;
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

uint16_t StreamSender::getInitialSequenceNumber() const {
    return initialSequenceNumber;
}

uint32_t StreamSender::getInitialRtpTimestamp() const {
    return initialRtpTimestamp;
}

void StreamSender::runSendLoop() {
    LOGI(kTag, "开始发送：%zu 帧，SSRC=%08X，初始 seq=%u，初始时间戳=%u", accessUnits->size(), ssrc,
         initialSequenceNumber, initialRtpTimestamp);
    RtpPacketizer packetizer(codec, kPayloadType, ssrc, initialSequenceNumber, kMaxRtpPayloadBytes);
    FramePacer pacer;
    pacer.start();
    const double startTimeMs = getNowMs();
    std::vector<std::vector<uint8_t>> rtpPackets;
    std::vector<uint8_t> interleavedBytes;
    int64_t sentFrameCount = 0;

    for (const AccessUnit &accessUnit : *accessUnits) {
        if (isStopRequested) {
            break;
        }
        // 第 1 步 节流：第 k 帧在 k / 30 秒时发
        pacer.sleepUntilFrame(sentFrameCount, kFramesPerSecond);

        // 第 2 步 打包：同一帧的所有 NAL 用同一个时间戳；uint32_t 加法溢出自动回绕，正好符合 RTP 时间戳的回绕。
        //   时间戳的意思是“这一帧该在什么时刻显示”，单位 1/90000 秒；30 fps 时每帧 +3000。
        //   只有这一帧最后一个 NAL 的最后一个包 M=1，接收端看到 M=1 就把攒好的包拼成一帧送去解码
        const uint32_t rtpTimestamp =
            initialRtpTimestamp + static_cast<uint32_t>(sentFrameCount * kRtpTimestampStepPerFrame);
        rtpPackets.clear();
        for (size_t nalIndex = 0; nalIndex < accessUnit.nalUnits.size(); ++nalIndex) {
            const std::vector<uint8_t> &nal = accessUnit.nalUnits[nalIndex];
            const bool isLastNalOfFrame = nalIndex + 1 == accessUnit.nalUnits.size();
            packetizer.packetizeNal(nal.data(), nal.size(), rtpTimestamp, isLastNalOfFrame, rtpPackets);
        }

        // 第 3 步 一帧的所有包加上 interleaved 头拼成一块，一次发出（少几次 send 和加锁）。
        //   每个包前面的 '$' 头告诉接收端“后面是通道几的二进制数据，有多长”，接收端才能在 TCP 字节流里切出一个个 RTP 包
        interleavedBytes.clear();
        for (const std::vector<uint8_t> &rtpPacket : rtpPackets) {
            appendInterleavedFrame(rtpChannel, rtpPacket.data(), rtpPacket.size(), interleavedBytes);
        }
        if (!sendBytes(interleavedBytes.data(), interleavedBytes.size())) {
            LOGW(kTag, "发送失败（客户端断开了？），停止发送");
            return;
        }
        ++sentFrameCount;
        if (sentFrameCount % 300 == 0) {
            LOGI(kTag, "已发 %lld 帧，%lld 个 RTP 包（FU 分片 %lld 个），用时 %.1f 秒",
                 static_cast<long long>(sentFrameCount), static_cast<long long>(packetizer.getPacketCount()),
                 static_cast<long long>(packetizer.getFuPacketCount()), (getNowMs() - startTimeMs) / 1000.0);
        }
    }

    LOGI(kTag, "发送结束：%lld 帧，%lld 个 RTP 包（FU 分片 %lld 个），总用时 %.2f 秒%s",
         static_cast<long long>(sentFrameCount), static_cast<long long>(packetizer.getPacketCount()),
         static_cast<long long>(packetizer.getFuPacketCount()), (getNowMs() - startTimeMs) / 1000.0,
         isStopRequested ? "（被 stop 打断）" : "");
    if (!isStopRequested && onStreamEnd) {
        onStreamEnd();
    }
}
