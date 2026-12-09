//
// Created by DEV on 2026/11/26.
//

#include "decode_stage.h"

#include <unistd.h>

static const char* const kTag = "DecodeStage";
bool DecodeStage::open(const char* streamPath, MppCodingType codingType, const char* _logName) {
    this->logName = _logName;
    return reader.open(streamPath) && decoder.open(codingType, _logName);
}

ReadFrameResult DecodeStage::readNextFrame(MppFramePtr& decodedFramePtr) {
    while (true) {
        if (isOutputEos) {
            return ReadFrameResult::EndOfStream;
        }

        MppFramePtr outputFramePtr;
        // step 1:
        auto frameResult = decoder.takeFrame(outputFramePtr);
        // step 1-1:
        if (frameResult == TakeFrameResult::Error) {
            return ReadFrameResult::Error;
        }
        // step 1-2:
        if (frameResult == TakeFrameResult::GotFrame) {
            auto rawFrame = outputFramePtr.get();
            if (mpp_frame_get_eos(rawFrame)) {
                isOutputEos = true;
            }
            RK_U32 errorInfo   = mpp_frame_get_errinfo(rawFrame);
            RK_U32 discardFlag = mpp_frame_get_discard(rawFrame);
            if (errorInfo || discardFlag) {
                errorFrameCount++;
                LOGW(kTag, "[%s] 跳过错误帧：errinfo 0x%x，discard %u", logName.c_str(), errorInfo, discardFlag);
                continue;
            }
            if (mpp_frame_get_buffer(rawFrame)) {
                if (ptsFrameRate>0) {
                    //: ptsUs = 帧序号 × 1000000 ÷ 帧率
                    // 第几帧（从 0 开始）× 每帧多少微秒。decodedFrameCount 还没 ++，正好就是这一帧的序号
                    // 先乘后除，并且用 int64_t：60 fps 那路 3606 帧，最后一帧序号 3605，3605 × 1000000 ≈ 36 亿，超过 int 的上限（约 21 亿）
                    const int64_t ptsUs = static_cast<int64_t>(decodedFrameCount) * 1000000 / ptsFrameRate;
                    // mpp_frame_set_pts：把时间戳写进 MppFrame 的 pts 字段（RK_S64）。
                    // MPP 不规定单位，由打时间戳的人定，这里用微秒；拼图线程在 tryPopIfDue 里用 mpp_frame_get_pts 读出来
                    mpp_frame_set_pts(rawFrame, ptsUs);

                }
                decodedFrameCount++;
                decodedFramePtr = std::move(outputFramePtr);
                return ReadFrameResult::Frame;
            }
        }

        // step 2:
        if (!hasPendingChunk && !isInputEos) {
            bool isLastChunk = false;
            if (!reader.readChunk(pendingChunk, isLastChunk)) {
                return ReadFrameResult::Error;
            }
            hasPendingChunk = true;
            isInputEos      = isLastChunk;
        }

        // step 3:送进解码器
        if (hasPendingChunk) {
            auto feedResult = decoder.putPacket(pendingChunk.data(), pendingChunk.size(), isInputEos);
            if (feedResult == PutPacketResult::Error) {
                return ReadFrameResult::Error;
            }

            if (feedResult == PutPacketResult::Accepted) {
                hasPendingChunk = false;
                continue;
            }
        }
        usleep(1000); // 1000 微秒 = 1 ms。码流都送完了、帧还没出来时，也在这里等
    }
}
