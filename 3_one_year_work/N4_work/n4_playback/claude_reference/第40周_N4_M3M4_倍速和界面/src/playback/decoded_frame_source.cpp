#include "playback/decoded_frame_source.h"

#include <algorithm>

#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "DecodedFrameSource";

// 发完 EOS 后最多等这么久还没等到 EOS 帧，就当结束了（推断够用：MPP 解一帧 1080p 是毫秒级）
static constexpr int64_t kEndOfStreamDrainTimeoutUs = 2'000'000;

bool DecodedFrameSource::ensureDecoderCreated() {
    if (decoderPtr) {
        return true;
    }
    const AVCodecID codecId = segmentReader.getCurrentCodecId();
    MppCodingType codingType = MPP_VIDEO_CodingUnused;
    if (codecId == AV_CODEC_ID_H264) {
        codingType = MPP_VIDEO_CodingAVC;
    } else if (codecId == AV_CODEC_ID_HEVC) {
        codingType = MPP_VIDEO_CodingHEVC;
    } else {
        LOGE(kTag, "不支持的编码格式 %s", avcodec_get_name(codecId));
        return false;
    }
    auto newDecoderPtr = std::make_unique<MppVideoDecoder>();
    if (!newDecoderPtr->init(codingType)) {
        return false;
    }
    if (shouldUseImmediateOutput) {
        newDecoderPtr->setImmediateOutput(true);
    }
    decoderPtr = std::move(newDecoderPtr);
    return true;
}

void DecodedFrameSource::setShouldUseImmediateOutput(bool requestedShouldUseImmediateOutput) {
    shouldUseImmediateOutput = requestedShouldUseImmediateOutput;
    if (decoderPtr) {
        decoderPtr->setImmediateOutput(shouldUseImmediateOutput);
    }
}

LocateResult DecodedFrameSource::seekTo(int64_t targetTimeMs) {
    if (decoderPtr) {
        decoderPtr->reset(); // 丢掉旧位置的码流和帧，回到“等关键帧”
    }
    hasPendingPacket = false;
    hasSentEndOfStream = false;
    hasReceivedEndOfStream = false;
    firstPacketTimeUsAfterSeek = -1;
    const LocateResult locateResult = segmentReader.openAt(targetTimeMs);
    if (segmentReader.getCurrentSegmentIndex() >= 0 && !ensureDecoderCreated()) {
        hasReceivedEndOfStream = true; // 解码器建不起来：之后 decodeNextFrame 直接返回结束
    }
    return locateResult;
}

DecodeResult DecodedFrameSource::decodeNextFrame(MppFramePtr &outputFramePtr, int64_t &frameTimeUs) {
    if (hasReceivedEndOfStream || !decoderPtr) {
        return DecodeResult::EndOfRecording;
    }
    const int64_t waitStartUs = getSteadyTimeUs();
    while (true) {
        // 第 1 步 先取：解码器里有现成的帧就直接返回
        MppFramePtr framePtr;
        const GetFrameResult getResult = decoderPtr->getFrame(framePtr);
        if (getResult == GetFrameResult::Error) {
            return DecodeResult::Error;
        }
        if (getResult == GetFrameResult::Frame) {
            MppFrame frame = framePtr.get();
            const bool isEndOfStream = mpp_frame_get_eos(frame) != 0;
            const bool hasPicture = mpp_frame_get_buffer(frame) != nullptr;
            if (hasPicture && mpp_frame_get_errinfo(frame) == 0 && mpp_frame_get_discard(frame) == 0) {
                hasReceivedEndOfStream = isEndOfStream; // 最后一帧可能同时带画面和 EOS
                frameTimeUs = mpp_frame_get_pts(frame);
                outputFramePtr = std::move(framePtr);
                const int64_t decodeUs = getSteadyTimeUs() - waitStartUs;
                stats.decodedFrameCount++;
                stats.totalDecodeUs += decodeUs;
                stats.maxDecodeUs = std::max(stats.maxDecodeUs, decodeUs);
                return DecodeResult::Frame;
            }
            if (hasPicture) {
                stats.errorFrameCount++;
            }
            if (isEndOfStream) {
                hasReceivedEndOfStream = true;
                return DecodeResult::EndOfRecording;
            }
            continue;
        }

        // 第 2 步 没有帧：码流已经送完就等解码器吐完剩下的帧
        if (hasSentEndOfStream) {
            if (getSteadyTimeUs() - endOfStreamSentUs > kEndOfStreamDrainTimeoutUs) {
                LOGW(kTag, "发了 EOS 2 秒还没等到 EOS 帧，当作结束");
                hasReceivedEndOfStream = true;
                return DecodeResult::EndOfRecording;
            }
            sleepForUs(1000);
            continue;
        }

        // 第 3 步 读一个包（上次没送进去的先送那个）
        if (!hasPendingPacket) {
            const SegmentReadResult readResult = segmentReader.readVideoPacket(pendingPacket);
            if (readResult == SegmentReadResult::Error) {
                return DecodeResult::Error;
            }
            if (readResult == SegmentReadResult::EndOfRecording) {
                const FeedResult feedResult = decoderPtr->feedEndOfStream();
                if (feedResult == FeedResult::Error) {
                    return DecodeResult::Error;
                }
                if (feedResult == FeedResult::Sent) {
                    hasSentEndOfStream = true;
                    endOfStreamSentUs = getSteadyTimeUs();
                } else {
                    sleepForUs(1000); // 输入队列满：等一会儿再发 EOS（下一圈先取帧）
                }
                continue;
            }
            if (shouldDecodeKeyFramesOnly && !pendingPacket.isKeyFrame) {
                stats.skippedPacketCount++; // I 帧模式：P 帧读出来就扔（还是要从文件里读出来，读盘量不变）
                continue;
            }
            if (firstPacketTimeUsAfterSeek < 0) {
                firstPacketTimeUsAfterSeek = pendingPacket.frameTimeUs;
            }
            hasPendingPacket = true;
        }

        // 第 4 步 送包。pts 送墙上时间（微秒），解出来的帧上原样取回
        AVPacket *packet = pendingPacket.packetPtr.get();
        const FeedResult feedResult = decoderPtr->feedPacket(packet->data, static_cast<size_t>(packet->size),
                                                            pendingPacket.frameTimeUs);
        if (feedResult == FeedResult::Error) {
            return DecodeResult::Error;
        }
        if (feedResult == FeedResult::Sent) {
            hasPendingPacket = false;
        } else {
            sleepForUs(1000); // 输入队列满：等解码器消化一些，下一圈先取帧
        }
    }
}
