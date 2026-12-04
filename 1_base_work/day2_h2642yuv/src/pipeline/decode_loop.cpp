#include "pipeline/decode_loop.h"

#include <chrono>
#include <cstdio>
#include <thread>

DecodeLoop::DecodeLoop(StreamFileReader &requestedReader, MppDecoder &requestedDecoder,
                       YuvFileWriter *requestedYuvWriter, int requestedTargetFrameCount) :
    reader(requestedReader), decoder(requestedDecoder), yuvWriter(requestedYuvWriter),
    targetFrameCount(requestedTargetFrameCount) {}

void DecodeLoop::run() {
    bool isFinished = false;
    while (!isFinished && !isStopRequested) {
        // 第 1 步 读一块码流（4 KB，不按帧切）
        StreamChunk chunk = reader.readNextChunk();
        bool isEos = chunk.isLastChunk;

        // 第 2 步 文件读完了但还要继续解：回到文件开头，这一块不当成最后一包
        if (isEos && shouldLoopInput()) {
            reader.rewindToStart();
            isEos = false;
        }

        // 第 3 步 送进解码器，并把这期间解出来的帧都取走
        isFinished = feedChunkAndDrainFrames(chunk, isEos);
    }
}

void DecodeLoop::requestStop() { isStopRequested = true; }

bool DecodeLoop::feedChunkAndDrainFrames(const StreamChunk &chunk, bool isEos) {
    bool isPacketAccepted = false;

    while (!isStopRequested) {
        // 第 1 步 送包（上一轮没送进去就再送一次同样的数据）
        if (!isPacketAccepted) {
            PutPacketResult putResult = decoder.putPacket(chunk.data, chunk.sizeBytes, isEos);
            if (putResult == PutPacketResult::Error) {
                return true;
            }
            isPacketAccepted = (putResult == PutPacketResult::Accepted);
        }

        // 第 2 步 取帧。为什么每次送包后都要取：解码器的输出队列不取走就会满，满了它就不再收新的码流
        bool hasReceivedEosFrame = false;
        if (!drainFrames(isPacketAccepted && isEos, hasReceivedEosFrame)) {
            return true;
        }
        if (hasReachedTarget(hasReceivedEosFrame)) {
            return true;
        }

        // 第 3 步 这一包送进去了，回 run() 读下一块
        if (isPacketAccepted) {
            return false;
        }

        // 第 4 步 输入队列满：刚才已经取走了一些帧，等 1 ms 让解码器消化，再送
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

bool DecodeLoop::drainFrames(bool shouldWaitForEosFrame, bool &hasReceivedEosFrame) {
    while (!isStopRequested) {
        MppFramePtr decodedFramePtr;
        GetFrameResult getResult = decoder.getFrame(decodedFramePtr);

        if (getResult == GetFrameResult::Error) {
            return false;
        }

        if (getResult == GetFrameResult::GotFrame) {
            // 先看 EOS 标志再处理：最后一帧可能既带图像又带 EOS
            if (mpp_frame_get_eos(decodedFramePtr.get())) {
                hasReceivedEosFrame = true;
            }
            consumeDecodedFrame(decodedFramePtr.get());
            if (hasReceivedEosFrame || hasReachedTarget(hasReceivedEosFrame)) {
                return true;
            }
            continue; // 解码器可能还有帧，接着取
        }

        // NoFrameYet：EOS 包已经送进去时，解码器里可能还缓存着几帧（B 帧重排序），等它吐完
        if (shouldWaitForEosFrame && !hasReceivedEosFrame) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        return true;
    }
    return true;
}

void DecodeLoop::consumeDecodedFrame(MppFrame decodedFrame) {
    // 码流结束时解码器可能给一个只有 EOS 标志、没有图像的空帧，不算数
    if (mpp_frame_get_buffer(decodedFrame) == nullptr) {
        return;
    }

    decodedFrameCount++;

    // errinfo 非 0：这一帧解码时出了错（比如参考帧丢了），图像可能花屏，不写进文件
    RK_U32 errorInfo = mpp_frame_get_errinfo(decodedFrame);
    if (errorInfo != 0) {
        printf("[loop] 第 %d 帧有错误 errinfo=0x%x，不写文件\n", decodedFrameCount, errorInfo);
        return;
    }

    if (yuvWriter != nullptr) {
        yuvWriter->writeFrame(decodedFrame);
    }
}

bool DecodeLoop::shouldLoopInput() const {
    if (targetFrameCount < 0) {
        return true; // 无限循环
    }
    if (targetFrameCount == 0) {
        return false; // 解到文件结束为止
    }
    return decodedFrameCount < targetFrameCount; // 帧数还没够
}

bool DecodeLoop::hasReachedTarget(bool hasReceivedEosFrame) const {
    if (targetFrameCount > 0) {
        return decodedFrameCount >= targetFrameCount;
    }
    if (targetFrameCount == 0) {
        return hasReceivedEosFrame;
    }
    return false; // 无限循环：只靠 requestStop() 停
}
