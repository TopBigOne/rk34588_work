#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "config/nvr_config.h"
#include "event/event_index.h"
#include "event/event_recorder.h"
#include "pipeline/detect_stage.h"
#include "pipeline/encoded_frame_queue.h"
#include "pipeline/frame_queue.h"
#include "pipeline/shared_record_storage.h"
#include "pipeline/stream_decode_stage.h"
#include "storage/segment_recorder.h"

// 统计：各线程用 atomic 记，getStats 随时读一份
struct ChannelStats {
    int channelIndex = 0;
    std::string streamText;         // “H.264 1920x1080”，没连上过是空的
    bool isConnected = false;
    int reconnectCount = 0;
    int64_t receivedFrameCount = 0;
    int64_t receivedBytes = 0;
    int64_t recordQueueDroppedFrameCount = 0;
    int64_t decodeQueueDroppedFrameCount = 0;
    int64_t recordedFrameCount = 0;
    int closedSegmentCount = 0;
    int recordWriteErrorCount = 0;
    int64_t decodedFrameCount = 0;
    int64_t previewDroppedFrameCount = 0;
};

// 一路：接收（含重连）、录像、解码 3 个线程（计划 4.2 节）
//   接收线程：FfmpegFrameSource.receiveNextFrame → 同一个 shared_ptr 放进录像队列和解码队列
//   录像线程：录像队列 → SegmentRecorder（锁 SharedRecordStorage）；开了检测的那一路还喂 EventRecorder
//   解码线程：StreamDecodeStage
class NvrChannel {
public:
    // recordStorage、eventIndex 要活得比这个对象久；eventIndex 只在 shouldDetect 时用，可以是 nullptr
    NvrChannel(const ChannelConfig &requestedChannelConfig, const NvrConfig &requestedNvrConfig,
               SharedRecordStorage &requestedRecordStorage, EventIndex *requestedEventIndex);
    ~NvrChannel();
    NvrChannel(const NvrChannel &) = delete;
    NvrChannel &operator=(const NvrChannel &) = delete;

    // 起 3 个线程。连不上不算失败：接收线程自己隔一会儿重试
    bool start();
    // 只设标志：接收线程最多卡在 av_read_frame 里 stimeout（5 秒）
    void requestStop();
    // 等 3 个线程退出：接收线程退出时关两个码流队列 → 录像线程写完最后一段、close → 解码线程排空、关预览队列
    void join();

    FrameQueue &getPreviewQueue() { return previewQueue; }
    LatestFrameSlot *getDetectSlot() { return detectSlotPtr.get(); } // 没开检测是 nullptr
    // 检测线程调用：转给 EventRecorder（还没连上、EventRecorder 还没 init 时直接丢掉）
    void onDetectionResult(const DetectionResult &detectionResult);
    ChannelStats getStats() const;
    int getChannelIndex() const { return channelConfig.channelIndex; }

private:
    void runReceiveLoop();
    void runRecordLoop();
    void handleNewStream(const StreamInfo &streamInfo);
    bool sleepUnlessStopped(int durationMs);

    const ChannelConfig channelConfig;
    const NvrConfig nvrConfig;
    const std::string logName;
    SharedRecordStorage &recordStorage;
    EventIndex *eventIndex = nullptr;

    // 声明顺序 = 析构的反顺序：decodeStage 里有解码器（内存池），要比预览队列、检测槽里的帧晚析构，所以放最前面
    StreamDecodeStage decodeStage;
    FrameQueue previewQueue;
    std::unique_ptr<LatestFrameSlot> detectSlotPtr;
    EncodedFrameQueue recordQueue;
    EncodedFrameQueue decodeQueue;
    SegmentRecorder segmentRecorder;      // 只在录像线程里用，用之前锁 recordStorage.mutex
    bool isSegmentRecorderOpened = false; // 只在录像线程里用
    std::unique_ptr<EventRecorder> eventRecorderPtr;
    std::atomic<bool> isEventRecorderReady{false};

    std::thread receiveThread;
    std::thread recordThread;
    std::mutex stopMutex;
    std::condition_variable stopRequested;
    std::atomic<bool> isStopRequested{false};

    mutable std::mutex streamTextMutex;
    std::string streamText;
    std::atomic<bool> isConnected{false};
    std::atomic<int> reconnectCount{0};
    std::atomic<int64_t> receivedFrameCount{0};
    std::atomic<int64_t> receivedBytes{0};
    std::atomic<int64_t> recordedFrameCount{0};
    std::atomic<int> closedSegmentCount{0};
    std::atomic<int> recordWriteErrorCount{0};
};
