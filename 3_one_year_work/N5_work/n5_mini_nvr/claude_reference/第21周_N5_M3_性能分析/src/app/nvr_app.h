#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/detection_types.h"
#include "config/nvr_config.h"
#include "event/event_index.h"
#include "npu/object_detector.h"
#include "pipeline/detect_stage.h"
#include "pipeline/mosaic_compose_stage.h"
#include "pipeline/nvr_channel.h"
#include "pipeline/shared_record_storage.h"
#include "sync/master_clock.h"
#include "video/rgbx_picture.h"

// 拼图线程每拼好一张，转成 RGBX 交给它（在拼图线程里调用；界面那边自己 post 到主线程）
using MosaicPictureCallback = std::function<void(const RgbxPicture &mosaicPicture)>;

// 整台 NVR：按配置建所有对象，管启动顺序和退出顺序（计划 4.2 节“所有权和退出顺序”）
class NvrApp {
public:
    explicit NvrApp(const NvrConfig &requestedConfig);
    ~NvrApp(); // 没 stop 过就先 stop
    NvrApp(const NvrApp &) = delete;
    NvrApp &operator=(const NvrApp &) = delete;

    // 打开两个索引、修复上次没关好的段、建 4 路、拼图、检测，起所有线程。false = 失败（已打印原因，已经起的已经停了）
    bool start(MosaicPictureCallback requestedPictureCallback);
    // 退出顺序：① 4 路 requestStop ② 4 路 join（录像写完、解码排空）③ 拼图线程停 ④ 检测槽关、检测线程 join
    void stop();
    // 每 10 秒打一次：每路的收 / 录 / 解 / 丢、重连，拼图张数，检测帧数
    void printStats() const;
    // 界面下面那一行字
    std::string buildStatusText() const;

private:
    void runComposeLoop();
    void onDetectedFrame(const DetectionResult &detectionResult); // 检测线程里调用
    void drawLatestDetectionsOnMosaic();                          // 拼图线程里调用

    const NvrConfig config;
    MosaicPictureCallback pictureCallback;
    bool isStarted = false;

    SharedRecordStorage recordStorage;
    EventIndex eventIndex;
    std::vector<std::unique_ptr<NvrChannel>> channelPtrs;
    NvrChannel *detectChannel = nullptr; // 开了检测的那一路，没有就是 nullptr

    ObjectDetector detector;
    DetectStage detectStage;
    bool isDetectStarted = false;

    MosaicComposeStage mosaicStage;
    MasterClock masterClock;
    std::thread composeThread;
    std::atomic<bool> isComposeStopRequested{false};
    std::atomic<int64_t> composedMosaicCount{0};
    std::atomic<int64_t> composeErrorCount{0};

    mutable std::mutex detectionMutex;
    DetectionResult latestDetectionResult;
    double latestDetectionTimeMs = -1; // 收到 latestDetectionResult 时的 getNowMs()；太旧的框不画
};
