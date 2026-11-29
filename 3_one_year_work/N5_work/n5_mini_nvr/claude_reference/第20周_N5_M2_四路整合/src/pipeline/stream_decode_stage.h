#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "decoder/mpp_decoder.h"
#include "pipeline/detect_stage.h"
#include "pipeline/encoded_frame_queue.h"
#include "pipeline/frame_queue.h"

// 一路的解码线程：码流队列 → MppDecoder → 预览队列（满了丢最旧）；有检测槽的话，同一帧再放一份进检测槽。
// N10 的 DecodeStage 里装的是读文件的 StreamFileReader，直播用不了，所以新写这个。
// 帧的 pts = extendedRtpTimestamp 换算成微秒（EventRecorder 拿检测结果的 ptsUs 和码流时间比，必须是同一个时间轴）
class StreamDecodeStage {
public:
    StreamDecodeStage() = default;
    ~StreamDecodeStage();
    StreamDecodeStage(const StreamDecodeStage &) = delete;
    StreamDecodeStage &operator=(const StreamDecodeStage &) = delete;

    // detectSlot 可以是 nullptr。三个输入输出都要活得比 join 久
    bool start(int requestedChannelIndex, EncodedFrameQueue &requestedInputQueue, FrameQueue &requestedPreviewQueue,
               LatestFrameSlot *requestedDetectSlot);
    // 输入队列 closeInput 以后：解完剩下的帧、送 EOS 排空，再 closeInput 预览队列
    void join();

    int64_t getDecodedFrameCount() const { return decodedFrameCount.load(); }
    int64_t getPreviewDroppedFrameCount() const { return previewDroppedFrameCount.load(); }
    int getDecoderCreateCount() const { return decoderCreateCount.load(); }

private:
    void runDecodeLoop();
    bool createDecoderIfNeeded(const StreamInfo &streamInfo);
    bool feedFrame(const uint8_t *data, size_t sizeBytes, bool isEos, int64_t ptsUs);
    bool drainDecodedFrames(); // 把现在能取的帧都取出来交出去；false = 出错
    void deliverDecodedFrame(MppFramePtr framePtr);

    int channelIndex = 0;
    std::string logName;
    EncodedFrameQueue *inputQueue = nullptr;
    FrameQueue *previewQueue = nullptr;
    LatestFrameSlot *detectSlot = nullptr;
    std::thread decodeThread;
    // 编码格式变了（重连后换了一路流）要换解码器。旧解码器先不销毁：预览队列、检测槽里可能还有它内存池的帧，
    // 等 join 以后随这个对象一起析构。正常运行一路只会建一次
    std::vector<std::unique_ptr<MppDecoder>> retiredDecoderPtrs;
    std::unique_ptr<MppDecoder> decoderPtr;
    VideoCodec decoderCodec = VideoCodec::H264;
    int clockRateHz = 90000;
    bool isWaitingForKeyFrame = true;
    // 这次连接的 VPS/SPS/PPS（Annex-B，来自 SDP 的 sprop-*）。有的流只在 SDP 里给参数集、帧里不带
    // （2026-11-29 实测：videotoolbox 编的片子封进 MKV 再推 RTSP 就是这样），MPP 拿不到 SPS 就一帧也解不出来，
    // 所以每次（重新）开始的第一个关键帧前面都补一份
    std::vector<uint8_t> parameterSetsAnnexB;
    std::vector<uint8_t> keyFrameWithParameterSets; // 拼接用的缓冲，复用避免每次分配
    std::atomic<int64_t> decodedFrameCount{0};
    std::atomic<int64_t> previewDroppedFrameCount{0};
    std::atomic<int> decoderCreateCount{0};
};
