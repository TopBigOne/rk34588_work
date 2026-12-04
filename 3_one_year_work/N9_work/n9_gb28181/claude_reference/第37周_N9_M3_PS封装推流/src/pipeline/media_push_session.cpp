#include "pipeline/media_push_session.h"

#include <vector>

#include "common/log.h"
#include "ps/ps_muxer.h"
#include "rtp/rtp_ps_sender.h"
#include "source/annexb_frame_builder.h"

static const char *const kTag = "PushSession";
static constexpr int64_t kLogEveryFrameCount = 300;

MediaPushSession::MediaPushSession(std::unique_ptr<AccessUnitSource> requestedSourcePtr,
                                   const MediaPushTarget &requestedTarget)
    : sourcePtr(std::move(requestedSourcePtr)), target(requestedTarget) {}

MediaPushSession::~MediaPushSession() { stop(); }

bool MediaPushSession::start() {
    if (!sourcePtr || pushThread.joinable()) {
        return false;
    }
    isStopRequested = false;
    isThreadRunning = true;
    pushThread = std::thread(&MediaPushSession::runPushLoop, this);
    return true;
}

void MediaPushSession::stop() {
    isStopRequested = true;
    if (pushThread.joinable()) {
        pushThread.join();
        LOGI(kTag, "推流停止，共 %lld 帧", static_cast<long long>(sentFrameCount.load()));
    }
}

void MediaPushSession::runPushLoop() {
    RtpPsSender sender;
    if (!sender.open(target.receiverIp, target.receiverPort, target.ssrc, target.localRtpPort)) {
        isThreadRunning = false;
        return;
    }
    sender.setDropEveryNthPacket(target.dropEveryNthPacket);
    PsMuxer muxer;
    AccessUnit unit;
    std::vector<uint8_t> annexBBytes;
    std::vector<uint8_t> psBytes;
    int64_t frameIndex = 0;
    int64_t firstCaptureTimeUs = -1;
    while (!isStopRequested) {
        const SourceReadResult readResult = sourcePtr->readNextAccessUnit(unit); // 文件源在这里按 fps 节流
        if (readResult != SourceReadResult::Ok) {
            LOGW(kTag, "源%s，停止推流", readResult == SourceReadResult::EndOfStream ? "读完了" : "出错");
            break;
        }
        // 摄像头源有采集时间就用它；文件源（0）按帧号算
        int64_t ptsUs = frameIndex * 1000000 / target.fps;
        if (unit.captureTimeUs > 0) {
            firstCaptureTimeUs = firstCaptureTimeUs < 0 ? unit.captureTimeUs : firstCaptureTimeUs;
            ptsUs = unit.captureTimeUs - firstCaptureTimeUs;
        }
        buildAnnexBFrame(unit, sourcePtr->getParameterSets(), annexBBytes);
        psBytes.clear();
        muxer.muxVideoFrame(annexBBytes.data(), annexBBytes.size(), ptsUs, unit.isKeyFrame, psBytes);
        if (!sender.sendPsFrame(psBytes, convertUsTo90kHz(ptsUs))) {
            break;
        }
        ++frameIndex;
        sentFrameCount = frameIndex;
        if (frameIndex % kLogEveryFrameCount == 0) {
            LOGI(kTag, "已推 %lld 帧，RTP 包 %lld（故意丢 %lld）", static_cast<long long>(frameIndex),
                 static_cast<long long>(sender.getSentPacketCount()),
                 static_cast<long long>(sender.getDroppedPacketCount()));
        }
    }
    isThreadRunning = false;
}
