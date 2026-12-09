#include "app/m4_multi_client_stream.h"

#include <atomic>
#include <list>
#include <memory>
#include <thread>

#include "app/app_config.h"
#include "common/file_utils.h"
#include "common/log.h"
#include "common/socket_utils.h"
#include "pipeline/hub_subscriber_source.h"
#include "pipeline/rtsp_server.h"
#include "pipeline/stream_hub.h"
#include "rtsp/rtsp_session.h"
#include "source/file_access_unit_source.h"
#ifdef N1_HAS_CAMERA
#include "source/camera_access_unit_source.h"
#endif

static const char *const kTag = "M4";

// 没有新连接时，每隔这么久回收一次已结束的会话
static constexpr int kReapIntervalMs = 1000;

/**
 * 一个客户端连接：订阅者源 + 会话 + 跑会话的线程。
 * 销毁顺序：先 join 线程 → 析构会话（停发送线程、关 socket）→ 析构订阅者源（退订）
 */
struct ClientConnection {
    int connectionIndex = 0;
    std::unique_ptr<HubSubscriberSource> subscriberSourcePtr;
    std::unique_ptr<RtspSession> sessionPtr;
    std::thread sessionThread;
    std::atomic<bool> isFinished{false};

    ~ClientConnection() {
        if (sessionThread.joinable()) {
            sessionThread.join();
        }
        sessionPtr.reset();
        subscriberSourcePtr.reset();
    }
};

/**
 * @brief 按命令行创建码流源
 * @param[in]  options             命令行
 * @param[out] outputStreamName    URL 里的流名字
 * @param[out] outputFileSourceRaw 文件源时指向它（hub 每次启动源线程前回到第 0 帧用）；摄像头源时为 nullptr
 * @return 源；nullptr = 失败
 */
static std::unique_ptr<AccessUnitSource> createSource(const CommandLineOptions &options, std::string &outputStreamName,
                                                      FileAccessUnitSource *&outputFileSourceRaw) {
    outputFileSourceRaw = nullptr;
    if (options.sourceType == "file") {
        const std::string filePath = options.filePath.empty() ? kDefaultH264FilePath : options.filePath;
        auto fileSourcePtr = std::make_unique<FileAccessUnitSource>();
        if (!fileSourcePtr->open(filePath.c_str(), guessVideoCodecFromFileName(filePath.c_str()), options.shouldLoop)) {
            return nullptr;
        }
        outputStreamName = getFileName(filePath.c_str());
        outputFileSourceRaw = fileSourcePtr.get();
        return fileSourcePtr;
    }
#ifdef N1_HAS_CAMERA
    EncoderConfig encoderConfig;
    encoderConfig.width = kCameraWidth;
    encoderConfig.height = kCameraHeight;
    encoderConfig.fps = kFramesPerSecond;
    encoderConfig.gop = kCameraGopFrameCount;
    encoderConfig.codingType = options.cameraCodecName == "h265" ? MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
    auto cameraSourcePtr = std::make_unique<CameraAccessUnitSource>();
    if (!cameraSourcePtr->open(kCameraDevicePath, encoderConfig)) {
        return nullptr;
    }
    outputStreamName = kCameraStreamName;
    return cameraSourcePtr;
#else
    LOGE(kTag, "这个程序是在 Mac 上编的，没有摄像头和 MPP");
    return nullptr;
#endif
}

int runM4MultiClientStream(const CommandLineOptions &options) {
    // 第 1 步 源 + hub
    std::string streamName;
    FileAccessUnitSource *fileSourceRaw = nullptr;
    std::unique_ptr<AccessUnitSource> sourcePtr = createSource(options, streamName, fileSourceRaw);
    if (!sourcePtr) {
        return 1;
    }
    StreamDescription streamDescription;
    streamDescription.streamName = streamName;
    streamDescription.codec = sourcePtr->getCodec();
    streamDescription.parameterSets = sourcePtr->getParameterSets();
    std::function<void()> rewindSource;
    if (fileSourceRaw != nullptr) {
        rewindSource = [fileSourceRaw]() { fileSourceRaw->rewindToBeginning(); };
    }
    StreamHub hub(std::move(sourcePtr), rewindSource);
    printFaultInjectionConfig(options.faultInjection);

    // 第 2 步 监听
    ignoreSigpipe();
    RtspServer server;
    if (!server.listenOnPort(options.port)) {
        return 1;
    }
    LOGI(kTag, "等客户端（可以同时连多个）：ffplay -rtsp_transport tcp rtsp://localhost:%u/%s", options.port,
         streamName.c_str());

    // 第 3 步 accept 循环：每个连接一个会话线程；定期回收已结束的
    std::list<std::unique_ptr<ClientConnection>> connectionPtrs;
    int nextConnectionIndex = 1;
    while (true) {
        const int clientSocketFd = server.acceptClientWithTimeout(kReapIntervalMs);

        for (auto connectionIterator = connectionPtrs.begin(); connectionIterator != connectionPtrs.end();) {
            if ((*connectionIterator)->isFinished) {
                const int finishedIndex = (*connectionIterator)->connectionIndex;
                connectionIterator = connectionPtrs.erase(connectionIterator); // 析构：join、停发送、关 socket、退订
                LOGI(kTag, "回收连接 %d，还剩 %zu 个", finishedIndex, connectionPtrs.size());
            } else {
                ++connectionIterator;
            }
        }
        if (clientSocketFd < 0) {
            continue;
        }

        auto connectionPtr = std::make_unique<ClientConnection>();
        ClientConnection *connectionRaw = connectionPtr.get();
        connectionRaw->connectionIndex = nextConnectionIndex++;
        connectionRaw->subscriberSourcePtr = std::make_unique<HubSubscriberSource>(hub);
        connectionRaw->sessionPtr = std::make_unique<RtspSession>(
            clientSocketFd, streamDescription, connectionRaw->subscriberSourcePtr.get(), options.faultInjection);
        connectionRaw->sessionThread = std::thread([connectionRaw]() {
            connectionRaw->sessionPtr->runRequestLoop();
            connectionRaw->isFinished = true;
        });
        connectionPtrs.push_back(std::move(connectionPtr));
        LOGI(kTag, "连接 %d 开始，现在 %zu 个连接", connectionRaw->connectionIndex, connectionPtrs.size());
    }
    return 0;
}
