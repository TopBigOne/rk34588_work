#include "app/nvr_app.h"

#include "common/thread_name.h"

#include <sys/stat.h>

#include <algorithm>
#include <climits>
#include <cstdio>

#include "common/log.h"
#include "common/time_utils.h"
#include "overlay/nv12_box_drawer.h"
#include "storage/index_repairer.h"
#include "video/rga_color_converter.h"

static const char *const kTag = "NvrApp";
static constexpr int kMosaicColumnCount = 2;
static constexpr int kMosaicRowCount = 2;
static constexpr double kDetectionShowDurationMs = 1000; // 检测结果超过 1 秒没更新就不画框（检测线程停了或者卡了）
static constexpr int kBoxLineWidthPixels = 4;

NvrApp::NvrApp(const NvrConfig &requestedConfig) : config(requestedConfig) {}

NvrApp::~NvrApp() {
    stop();
}

bool NvrApp::start(MosaicPictureCallback requestedPictureCallback) {
    if (isStarted) {
        LOGE(kTag, "start 只能调用一次");
        return false;
    }
    isStarted = true;
    pictureCallback = std::move(requestedPictureCallback);

    // 第 1 步 录像索引：打开（不存在就建）→ 修复上次没关好的段（kill -9、断电）→ 循环覆盖
    if (!recordStorage.recordIndex.open(config.recordDatabasePath)) {
        LOGE(kTag, "录像索引打不开：%s（文件坏了的话先挪走，N3 的做法是退出，计划风险 12）",
             config.recordDatabasePath.c_str());
        stop();
        return false;
    }
    const int repairedCount = repairUnfinishedRecordings(recordStorage.recordIndex);
    LOGI(kTag, "启动修复：处理了 %d 条没关好的录像记录", repairedCount);
    recordStorage.storageReclaimerPtr =
            std::make_unique<StorageReclaimer>(recordStorage.recordIndex, config.storageQuota, config.recordRootPath);

    // 第 2 步 检测：模型、事件索引。开了检测的那一路才需要
    const bool hasDetectChannel = std::any_of(config.channels.begin(), config.channels.end(),
                                              [](const ChannelConfig &channelConfig) { return channelConfig.shouldDetect; });
    if (hasDetectChannel) {
        mkdir(config.eventDirectory.c_str(), 0755); // 已经有了返回 EEXIST，不用管；EventRecorder 自己建 chN 子目录
        if (!eventIndex.open(config.eventDatabasePath)) {
            LOGE(kTag, "事件索引打不开：%s", config.eventDatabasePath.c_str());
            stop();
            return false;
        }
        ObjectDetectorConfig detectorConfig;
        detectorConfig.boxThreshold = config.detectScoreThreshold;
        if (!detector.init(config.detectModelPath.c_str(), detectorConfig)) {
            LOGE(kTag, "检测模型加载失败：%s", config.detectModelPath.c_str());
            stop();
            return false;
        }
    }

    // 第 3 步 4 路：先全部建好，再一起 start
    for (const ChannelConfig &channelConfig : config.channels) {
        channelPtrs.push_back(std::make_unique<NvrChannel>(channelConfig, config, recordStorage,
                                                           channelConfig.shouldDetect ? &eventIndex : nullptr));
        if (channelConfig.shouldDetect) {
            detectChannel = channelPtrs.back().get();
        }
    }
    for (std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        if (!channelPtr->start()) {
            stop();
            return false;
        }
    }

    // 第 4 步 检测线程：只吃开了检测那一路的槽（只留最新一帧）
    if (detectChannel) {
        if (!detectStage.start(*detectChannel->getDetectSlot(), detector,
                               [this](MppFrame, const DetectionResult &detectionResult) {
                                   onDetectedFrame(detectionResult);
                               })) {
            stop();
            return false;
        }
        isDetectStarted = true;
    }

    // 第 5 步 拼图线程
    if (!mosaicStage.open(config.mosaicWidth, config.mosaicHeight, kMosaicColumnCount, kMosaicRowCount,
                          static_cast<int>(channelPtrs.size()))) {
        stop();
        return false;
    }
    composeThread = std::thread([this] { runComposeLoop(); });
    LOGI(kTag, "启动完成：%zu 路%s", channelPtrs.size(), detectChannel ? "，第 0 格检测" : "");
    return true;
}

void NvrApp::stop() {
    if (!isStarted) {
        return;
    }
    isStarted = false;
    const double stopStartMs = getNowMs();
    // ① 4 路都设停止标志：接收线程最多卡 stimeout（5 秒）才回来，先一起设，不要一路一路等
    for (std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        channelPtr->requestStop();
    }
    // ② 等 4 路退出：录像线程写完最后一段（trailer + 结束时间），解码线程排空、关预览队列
    for (std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        channelPtr->join();
    }
    // ③ 拼图线程：预览队列都关了，它下一拍看到停止标志就退出
    isComposeStopRequested = true;
    if (composeThread.joinable()) {
        composeThread.join();
    }
    // ④ 检测线程：槽已经在 NvrChannel::join 里关了，正在跑的那一次 detect 跑完就退出
    if (isDetectStarted) {
        detectStage.join();
        isDetectStarted = false;
    }
    LOGI(kTag, "全部线程退出，用了 %.0f ms", getNowMs() - stopStartMs);
    printStats();
    // ⑤ 对象析构（4 路的解码器、队列、索引连接）在 NvrApp 析构时按成员声明的反顺序进行
}

void NvrApp::runComposeLoop() {
    setCurrentThreadName("compose");
    std::vector<FrameQueue *> previewQueues;
    for (std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        previewQueues.push_back(&channelPtr->getPreviewQueue());
    }
    masterClock.start();
    const int64_t frameIntervalUs = 1000000 / config.mosaicFps;
    int64_t tickIndex = 0;
    while (!isComposeStopRequested) {
        tickIndex++;
        masterClock.sleepUntilPositionUs(tickIndex * frameIntervalUs);
        // 直播预览：每一格只显示最新解出来的那一帧（计划风险 3 的退路）。nowUs 给最大值 = 队列里的帧全部“到点”，
        // N0 M5 的 composeAlignedMosaic 会把它们都取出来，只贴最新的一帧，更早的算丢弃
        const ComposeResult composeResult = mosaicStage.composeAlignedMosaic(previewQueues, INT64_MAX);
        if (composeResult == ComposeResult::AllChannelsEnded || composeResult == ComposeResult::Aborted) {
            break;
        }
        if (composeResult == ComposeResult::Error) {
            composeErrorCount++;
            continue;
        }
        drawLatestDetectionsOnMosaic();
        composedMosaicCount++;
        if (pictureCallback) {
            RgbxPicture rgbxPicture;
            if (convertNv12PictureToRgbxByRga(mosaicStage.getMosaicPicture(), masterClock.getPositionUs(),
                                              config.mosaicWidth, config.mosaicHeight, rgbxPicture)) {
                pictureCallback(rgbxPicture);
            } else {
                composeErrorCount++;
            }
        }
    }
    LOGI(kTag, "拼图线程退出：拼了 %lld 张", static_cast<long long>(composedMosaicCount.load()));
}

void NvrApp::onDetectedFrame(const DetectionResult &detectionResult) {
    {
        std::lock_guard<std::mutex> lock(detectionMutex);
        latestDetectionResult = detectionResult;
        latestDetectionTimeMs = getNowMs();
    }
    detectChannel->onDetectionResult(detectionResult); // → EventRecorder：有人 / 没人
}

void NvrApp::drawLatestDetectionsOnMosaic() {
    if (!detectChannel) {
        return;
    }
    // 第 1 步 取最新的检测结果（拷一份，马上放锁：检测线程随时会写新的）
    DetectionResult detectionResult;
    {
        std::lock_guard<std::mutex> lock(detectionMutex);
        if (latestDetectionTimeMs < 0 || getNowMs() - latestDetectionTimeMs > kDetectionShowDurationMs) {
            return;
        }
        detectionResult = latestDetectionResult;
    }
    if (detectionResult.objects.empty() || detectionResult.sourceWidth <= 0 || detectionResult.sourceHeight <= 0) {
        return;
    }
    // 第 2 步 画在拼好的大图上（不画在解码帧上：那一帧可能正被检测线程读着，计划 7.1 节“和 N10 的不同”）。
    // 框是原图坐标，按格子缩放换算
    const Nv12Picture &mosaicPicture = mosaicStage.getMosaicPicture();
    auto *mosaicAddress = static_cast<uint8_t *>(mpp_buffer_get_ptr(mosaicPicture.mppBuf));
    if (!mosaicAddress) {
        return;
    }
    Nv12PlaneView planeView;
    planeView.yPlane = mosaicAddress;
    planeView.uvPlane = mosaicAddress + static_cast<size_t>(mosaicPicture.horStride) * mosaicPicture.verStride;
    planeView.width = mosaicPicture.width;
    planeView.height = mosaicPicture.height;
    planeView.horStride = mosaicPicture.horStride;
    const PictureRect cellRect = mosaicStage.getCellRect(detectChannel->getChannelIndex());
    mpp_buffer_sync_begin(mosaicPicture.mppBuf); // RGA 刚写过：让 CPU cache 里的旧内容作废
    for (const DetectedObject &object : detectionResult.objects) {
        if (object.classIndex != kPersonClassIndex) {
            continue;
        }
        DetectionBox cellBox;
        cellBox.left = cellRect.x + object.box.left * cellRect.width / detectionResult.sourceWidth;
        cellBox.right = cellRect.x + object.box.right * cellRect.width / detectionResult.sourceWidth;
        cellBox.top = cellRect.y + object.box.top * cellRect.height / detectionResult.sourceHeight;
        cellBox.bottom = cellRect.y + object.box.bottom * cellRect.height / detectionResult.sourceHeight;
        drawNv12Rectangle(planeView, cellBox, kNv12Green, kBoxLineWidthPixels);
    }
    mpp_buffer_sync_end(mosaicPicture.mppBuf); // CPU 画的写回内存，RGA 转 RGBX 时才看得到
}

void NvrApp::printStats() const {
    for (const std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        const ChannelStats stats = channelPtr->getStats();
        LOGI(kTag,
             "ch%d %-16s %s 收 %lld 帧 %.1f MB | 录 %lld 帧 %d 段 写错 %d | 解 %lld 帧 | 丢：录像队列 %lld 解码队列 %lld "
             "预览 %lld | 重连 %d",
             stats.channelIndex, stats.streamText.empty() ? "(未连上)" : stats.streamText.c_str(),
             stats.isConnected ? "在线" : "断开", static_cast<long long>(stats.receivedFrameCount),
             stats.receivedBytes / 1024.0 / 1024.0, static_cast<long long>(stats.recordedFrameCount),
             stats.closedSegmentCount, stats.recordWriteErrorCount, static_cast<long long>(stats.decodedFrameCount),
             static_cast<long long>(stats.recordQueueDroppedFrameCount),
             static_cast<long long>(stats.decodeQueueDroppedFrameCount),
             static_cast<long long>(stats.previewDroppedFrameCount), stats.reconnectCount);
    }
    LOGI(kTag, "拼图 %lld 张（出错 %lld）；检测 %d 帧", static_cast<long long>(composedMosaicCount.load()),
         static_cast<long long>(composeErrorCount.load()), detectStage.getDetectedFrameCount());
}

std::string NvrApp::buildStatusText() const {
    std::string statusText;
    for (const std::unique_ptr<NvrChannel> &channelPtr : channelPtrs) {
        const ChannelStats stats = channelPtr->getStats();
        char channelText[160];
        snprintf(channelText, sizeof(channelText), "ch%d %s %s 录%d段  ", stats.channelIndex,
                 stats.isConnected ? "在线" : "断开", stats.streamText.c_str(), stats.closedSegmentCount);
        statusText += channelText;
    }
    if (detectChannel) {
        statusText += "检测 " + std::to_string(detectStage.getDetectedFrameCount()) + " 帧";
    }
    return statusText;
}
