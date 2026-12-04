#include "pipeline/nvr_channel.h"

#include "common/thread_name.h"

#include <chrono>
#include <utility>

#include "common/log.h"
#include "common/time_utils.h"
#include "source/ffmpeg_frame_source.h"
#include "storage/mp4_file_writer.h"

static const char *const kTag = "NvrChannel";

NvrChannel::NvrChannel(const ChannelConfig &requestedChannelConfig, const NvrConfig &requestedNvrConfig,
                       SharedRecordStorage &requestedRecordStorage, EventIndex *requestedEventIndex)
    : channelConfig(requestedChannelConfig), nvrConfig(requestedNvrConfig),
      logName("ch" + std::to_string(requestedChannelConfig.channelIndex)), recordStorage(requestedRecordStorage),
      eventIndex(requestedEventIndex),
      previewQueue(static_cast<size_t>(requestedNvrConfig.previewQueueCapacityFrameCount)),
      recordQueue(static_cast<size_t>(requestedNvrConfig.recordQueueCapacityFrameCount), logName + " 录像队列", true),
      decodeQueue(static_cast<size_t>(requestedNvrConfig.decodeQueueCapacityFrameCount), logName + " 解码队列", false) {
    if (channelConfig.shouldDetect) {
        detectSlotPtr = std::make_unique<LatestFrameSlot>();
        eventRecorderPtr = std::make_unique<EventRecorder>();
    }
}

NvrChannel::~NvrChannel() {
    requestStop();
    join();
}

bool NvrChannel::start() {
    if (receiveThread.joinable()) {
        LOGE(kTag, "%s start 只能调用一次", logName.c_str());
        return false;
    }
    if (!decodeStage.start(channelConfig.channelIndex, decodeQueue, previewQueue, detectSlotPtr.get())) {
        return false;
    }
    recordThread = std::thread([this] { runRecordLoop(); });
    receiveThread = std::thread([this] { runReceiveLoop(); });
    return true;
}

void NvrChannel::requestStop() {
    {
        std::lock_guard<std::mutex> lock(stopMutex);
        isStopRequested = true;
    }
    stopRequested.notify_all();
}

void NvrChannel::join() {
    // 顺序：接收线程退出时关两个码流队列，录像、解码线程才会把剩下的帧处理完再退出
    if (receiveThread.joinable()) {
        receiveThread.join();
    }
    if (recordThread.joinable()) {
        recordThread.join();
    }
    decodeStage.join();
    if (detectSlotPtr) {
        detectSlotPtr->close(); // 检测线程等在 take 里的话叫醒它（NvrApp 那边还会再 close 一次，重复 close 没关系）
    }
}

bool NvrChannel::sleepUnlessStopped(int durationMs) {
    std::unique_lock<std::mutex> lock(stopMutex);
    return stopRequested.wait_for(lock, std::chrono::milliseconds(durationMs), [this] { return isStopRequested.load(); });
}

void NvrChannel::runReceiveLoop() {
    setCurrentThreadName(logName + "-recv");
    bool hasConnectedBefore = false;
    while (!isStopRequested) {
        // 第 1 步 连接。连不上隔 reconnectIntervalMs 再试；open 本身最多卡 stimeout（5 秒）
        FfmpegFrameSource source;
        const double openStartMs = getNowMs();
        if (!source.open(channelConfig.rtspUrl, 30)) {
            LOGW(kTag, "%s 连不上（%.0f ms），%d ms 后重试", logName.c_str(), getNowMs() - openStartMs,
                 nvrConfig.reconnectIntervalMs);
            if (sleepUnlessStopped(nvrConfig.reconnectIntervalMs)) {
                break;
            }
            continue;
        }
        auto streamInfoPtr = std::make_shared<const StreamInfo>(source.getStreamInfo());
        {
            std::lock_guard<std::mutex> lock(streamTextMutex);
            streamText = std::string(streamInfoPtr->codec == VideoCodec::H265 ? "H.265" : "H.264") + " " +
                         std::to_string(streamInfoPtr->width) + "x" + std::to_string(streamInfoPtr->height);
        }
        isConnected = true;
        LOGI(kTag, "%s 连上了（%.0f ms）：%s", logName.c_str(), getNowMs() - openStartMs, channelConfig.rtspUrl.c_str());

        // 第 2 步 收帧：一帧只 make_shared 一次，两个队列共用（不拷贝码流）
        bool isFirstFrame = true;
        double lastFrameMs = getNowMs();
        while (!isStopRequested) {
            EncodedFrame frame;
            const ReceiveResult receiveResult = source.receiveNextFrame(frame);
            if (receiveResult != ReceiveResult::FrameReady) {
                LOGW(kTag, "%s 断了（%s），距离最后一帧 %.0f ms", logName.c_str(),
                     receiveResult == ReceiveResult::Timeout ? "超时"
                     : receiveResult == ReceiveResult::StreamEnded ? "流结束" : "出错",
                     getNowMs() - lastFrameMs);
                break;
            }
            lastFrameMs = getNowMs();
            receivedFrameCount++;
            receivedBytes += static_cast<int64_t>(frame.annexBData.size());
            QueuedEncodedFrame queuedFrame;
            queuedFrame.framePtr = std::make_shared<const EncodedFrame>(std::move(frame));
            if (isFirstFrame) {
                queuedFrame.newStreamInfoPtr = streamInfoPtr;
                queuedFrame.isAfterGap = hasConnectedBefore; // 重连：中间断过
                isFirstFrame = false;
            }
            recordQueue.push(queuedFrame);
            decodeQueue.push(std::move(queuedFrame));
        }
        isConnected = false;
        hasConnectedBefore = true;
        source.close();
        if (isStopRequested) {
            break;
        }
        reconnectCount++;
        if (sleepUnlessStopped(nvrConfig.reconnectIntervalMs)) {
            break;
        }
    }
    // 第 3 步 不会再有帧了：录像、解码线程处理完队列里剩下的就退出
    recordQueue.closeInput();
    decodeQueue.closeInput();
    LOGI(kTag, "%s 接收线程退出：收 %lld 帧，重连 %d 次", logName.c_str(),
         static_cast<long long>(receivedFrameCount.load()), reconnectCount.load());
}

void NvrChannel::handleNewStream(const StreamInfo &streamInfo) {
    const VideoTrackParams trackParams = buildVideoTrackParams(streamInfo, streamInfo.width, streamInfo.height);
    {
        std::lock_guard<std::mutex> lock(recordStorage.mutex);
        if (!isSegmentRecorderOpened) {
            SegmentRecorderConfig recorderConfig;
            recorderConfig.recordRootPath = nvrConfig.recordRootPath;
            recorderConfig.channelIndex = channelConfig.channelIndex;
            recorderConfig.segmentDurationSeconds = nvrConfig.segmentDurationSeconds;
            recorderConfig.shouldFragment = true; // fMP4：断电时已经写下去的片段也能播（N3 M4）
            isSegmentRecorderOpened = segmentRecorder.open(recorderConfig, trackParams, &recordStorage.recordIndex,
                                                           recordStorage.storageReclaimerPtr.get());
            if (!isSegmentRecorderOpened) {
                LOGE(kTag, "%s 录像打不开，这一路只预览不录像", logName.c_str());
            }
        } else {
            // 重连：下一个 IDR 开新段，新段用这次连接的 SPS/PPS（编码参数可能变了）
            segmentRecorder.markDiscontinuity();
            segmentRecorder.updateTrackParams(trackParams);
        }
    }
    // EventRecorder 第一次连上时 init；重连后流参数变了它不知道（N10 的 EventRecorder 没有更新参数的接口），
    // 测试源每次推的都是同一个文件，参数不变（推断够用，1_实现记录.md 记了）
    if (eventRecorderPtr && !isEventRecorderReady) {
        EventRecorderConfig eventConfig;
        eventConfig.channelIndex = channelConfig.channelIndex;
        eventConfig.eventDirectory = nvrConfig.eventDirectory;
        if (eventRecorderPtr->init(eventConfig, streamInfo, eventIndex)) {
            isEventRecorderReady = true;
        } else {
            LOGE(kTag, "%s 事件录像打不开，只检测不录事件", logName.c_str());
        }
    }
}

void NvrChannel::runRecordLoop() {
    setCurrentThreadName(logName + "-record");
    QueuedEncodedFrame queuedFrame;
    bool hasLoggedWriteError = false;
    while (recordQueue.pop(queuedFrame) == EncodedPopResult::Frame) {
        if (queuedFrame.newStreamInfoPtr) {
            handleNewStream(*queuedFrame.newStreamInfoPtr);
        } else if (queuedFrame.isAfterGap && isSegmentRecorderOpened) {
            std::lock_guard<std::mutex> lock(recordStorage.mutex);
            segmentRecorder.markDiscontinuity(); // 录像队列满丢过帧：时间轴上有洞，开新段
        }
        if (isSegmentRecorderOpened) {
            std::lock_guard<std::mutex> lock(recordStorage.mutex);
            if (segmentRecorder.writeFrame(*queuedFrame.framePtr)) {
                hasLoggedWriteError = false;
            } else {
                recordWriteErrorCount++;
                if (!hasLoggedWriteError) {
                    LOGE(kTag, "%s 写录像失败（U 盘满了或拔了？），接着收，下一帧再试", logName.c_str());
                    hasLoggedWriteError = true;
                }
            }
            recordedFrameCount = segmentRecorder.getWrittenFrameCount();
            closedSegmentCount = segmentRecorder.getClosedSegmentCount();
        }
        // 事件录像不走 recordStorage 的锁：EventRecorder 自己有锁，写的是自己的文件和 event_index.db
        if (isEventRecorderReady) {
            eventRecorderPtr->onEncodedFrame(*queuedFrame.framePtr);
        }
    }
    // 输入结束：最后一段写完 trailer、补上结束时间；正在录的事件也收尾
    if (isSegmentRecorderOpened) {
        std::lock_guard<std::mutex> lock(recordStorage.mutex);
        segmentRecorder.close();
        closedSegmentCount = segmentRecorder.getClosedSegmentCount();
    }
    if (isEventRecorderReady) {
        eventRecorderPtr->closeOpenEvent();
    }
    LOGI(kTag, "%s 录像线程退出：写了 %lld 帧、%d 段，录像队列丢 %lld 帧", logName.c_str(),
         static_cast<long long>(recordedFrameCount.load()), closedSegmentCount.load(),
         static_cast<long long>(recordQueue.getDroppedFrameCount()));
}

void NvrChannel::onDetectionResult(const DetectionResult &detectionResult) {
    if (isEventRecorderReady) {
        eventRecorderPtr->onDetectionResult(detectionResult);
    }
}

ChannelStats NvrChannel::getStats() const {
    ChannelStats stats;
    stats.channelIndex = channelConfig.channelIndex;
    {
        std::lock_guard<std::mutex> lock(streamTextMutex);
        stats.streamText = streamText;
    }
    stats.isConnected = isConnected;
    stats.reconnectCount = reconnectCount;
    stats.receivedFrameCount = receivedFrameCount;
    stats.receivedBytes = receivedBytes;
    stats.recordQueueDroppedFrameCount = recordQueue.getDroppedFrameCount();
    stats.decodeQueueDroppedFrameCount = decodeQueue.getDroppedFrameCount();
    stats.recordedFrameCount = recordedFrameCount;
    stats.closedSegmentCount = closedSegmentCount;
    stats.recordWriteErrorCount = recordWriteErrorCount;
    stats.decodedFrameCount = decodeStage.getDecodedFrameCount();
    stats.previewDroppedFrameCount = decodeStage.getPreviewDroppedFrameCount();
    return stats;
}
