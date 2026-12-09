//
// Created by DEV on 2026/11/26.
//

#include "pipeline/decode_stage.h"

#include "common/log.h"
#include <unistd.h> // usleep
#include <utility> // std::move

static const char* const kTag = "DecodeStage";

/**
 * @brief 打开码流文件，创建这一路的解码器
 * @param[in] streamPath        码流文件路径
 * @param[in] codingType        码流格式
 * @param[in] requestedLogName  日志里的路名
 * @return true = 都成功；false = 失败
 * @note && 短路：文件打不开就不创建解码器
 */
bool DecodeStage::open(const char* streamPath, MppCodingType codingType, const char* requestedLogName) {
    logName = requestedLogName;
    return reader.open(streamPath) && decoder.open(codingType, requestedLogName);
}

/**
 * @brief 解出下一帧带画面的帧
 * @param[out] decodedFramePtr  解出来的帧
 * @return Frame / EndOfStream / Error
 * @note 每圈：第 1 步 先取帧（取到就返回）；第 2 步 手里没有待送的码流就读一块；第 3 步 送进解码器。
 *       先取后送：解码器里已经有解好的帧时直接交出去，不用多读一块文件
 */
DecodeFrameResult DecodeStage::decodeNextFrame(MppFramePtr& decodedFramePtr) {
    while (true) {
        if (isOutputEos) {
            return DecodeFrameResult::EndOfStream;
        }

        // 第 1 步 从解码器取帧（不阻塞）
        MppFramePtr takenFramePtr;
        const TakeFrameResult takeFrameResult = decoder.takeFrame(takenFramePtr);
        if (takeFrameResult == TakeFrameResult::Error) {
            return DecodeFrameResult::Error;
        }
        if (takeFrameResult == TakeFrameResult::GotFrame) {
            MppFrame rawFrame = takenFramePtr.get();
            // 1-1 EOS 标志：这是最后一帧。它可能带画面，也可能是没有 buffer 的空帧，所以先记下来，下面接着判断
            if (mpp_frame_get_eos(rawFrame)) {
                isOutputEos = true;
            }
            // 1-2 错误帧：errinfo 不为 0 = 这帧解码时出了错（例如码流坏了、缺参考帧）；discard 不为 0 = 解码器标记这帧应该丢掉。
            // 这两种画面可能花屏，跳过不交出去（rawFrame 随 takenFramePtr 析构释放）
            const RK_U32 errorInfo   = mpp_frame_get_errinfo(rawFrame);
            const RK_U32 discardFlag = mpp_frame_get_discard(rawFrame);
            if (errorInfo || discardFlag) {
                errorFrameCount++;
                LOGW(kTag, "[%s] 跳过错误帧：errinfo 0x%x，discard %u", logName.c_str(), errorInfo, discardFlag);
                continue;
            }
            // 1-3 带画面（有 buffer）的帧才交出去；只带 EOS 的空帧不交，下一圈开头返回 EndOfStream
            if (mpp_frame_get_buffer(rawFrame)) {
                if (ptsFrameRate > 0) {
                    // ptsUs = 帧序号 × 1000000 ÷ 帧率，即第几帧（从 0 开始）× 每帧多少微秒。
                    // decodedFrameCount 还没 ++，正好就是这一帧的序号。
                    // 先乘后除，并且用 int64_t：60 fps 那路 3606 帧，最后一帧序号 3605，3605 × 1000000 ≈ 36 亿，超过 int 的上限（约 21 亿）
                    const int64_t ptsUs = static_cast<int64_t>(decodedFrameCount) * 1000000 / ptsFrameRate;
                    // mpp_frame_set_pts：把时间戳写进 MppFrame 的 pts 字段（RK_S64）。
                    // MPP 不规定单位，由打时间戳的人定，这里用微秒；拼图线程在 tryPopIfDue 里用 mpp_frame_get_pts 读出来
                    mpp_frame_set_pts(rawFrame, ptsUs);
                }
                decodedFrameCount++;
                decodedFramePtr = std::move(takenFramePtr);
                return DecodeFrameResult::Frame;
            }
        }

        // 第 2 步 手里没有待送的码流、文件也没读完，就读下一块
        if (!hasPendingChunk && !isInputEos) {
            bool isLastChunk = false;
            if (!reader.readChunk(pendingChunk, isLastChunk)) {
                return DecodeFrameResult::Error;
            }
            hasPendingChunk = true;
            isInputEos      = isLastChunk; // 最后一块送的时候带上 EOS 标志
        }

        // 第 3 步 送进解码器。收下了就马上进下一圈；Full 说明解码器的输入队列满了，下面睡 1 ms 再送同一块
        if (hasPendingChunk) {
            const PutPacketResult putPacketResult =
                decoder.putPacket(pendingChunk.data(), pendingChunk.size(), isInputEos);
            if (putPacketResult == PutPacketResult::Error) {
                return DecodeFrameResult::Error;
            }
            if (putPacketResult == PutPacketResult::Accepted) {
                hasPendingChunk = false;
                continue;
            }
        }
        // 这一圈没有进展（没取到帧、码流也没送进去，或者码流已经送完在等最后几帧），睡一下再试，避免 CPU 空转
        usleep(1000); // 1000 微秒 = 1 ms
    }
}
