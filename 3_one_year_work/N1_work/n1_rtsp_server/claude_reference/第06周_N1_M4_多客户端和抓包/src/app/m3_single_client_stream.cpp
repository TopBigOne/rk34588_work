#include "app/m3_single_client_stream.h"

#include <cstring>
#include <functional>

#include "app/app_config.h"
#include "common/file_utils.h"
#include "common/fault_injection_config.h"
#include "common/log.h"
#include "common/socket_utils.h"
#include "pipeline/rtsp_server.h"
#include "rtsp/rtsp_session.h"
#include "source/file_access_unit_source.h"
#ifdef N1_HAS_CAMERA
#include "source/camera_access_unit_source.h"
#endif

// m1～m3 不做故障注入（开关只在 m4 起作用）
static const FaultInjectionConfig kNoFaultInjection;

static const char *const kTag = "M3";

/**
 * @brief 监听 8554，一次服务一个客户端：accept → 会话跑完 → 回去 accept
 * @param[in] source               码流源（文件源 / 摄像头源），同一时刻只有一个发送线程在读
 * @param[in] streamName           URL 里的流名字
 * @param[in] prepareForNextClient 每个新连接开始前调（文件源回到第 0 帧）；可以为空
 * @return 1 = 监听失败；成功时不返回
 */
static int serveClientsOneAtATime(AccessUnitSource &source, const std::string &streamName,
                                  const std::function<void()> &prepareForNextClient) {
    StreamDescription streamDescription;
    streamDescription.streamName = streamName;
    streamDescription.codec = source.getCodec();
    streamDescription.parameterSets = source.getParameterSets();

    ignoreSigpipe();
    RtspServer server;
    if (!server.listenOnPort(kRtspPort)) {
        return 1;
    }
    LOGI(kTag, "等客户端：ffplay -rtsp_transport tcp rtsp://localhost:%u/%s", kRtspPort, streamName.c_str());
    while (true) {
        const int clientSocketFd = server.acceptClient();
        if (clientSocketFd < 0) {
            continue;
        }
        if (prepareForNextClient) {
            prepareForNextClient();
        }
        RtspSession session(clientSocketFd, streamDescription, &source, kNoFaultInjection);
        session.runRequestLoop();
        LOGI(kTag, "连接结束，回去等下一个客户端");
    }
    return 0;
}

int runSingleClientFileStream(const char *filePath, bool shouldLoop) {
    FileAccessUnitSource fileSource;
    if (!fileSource.open(filePath, guessVideoCodecFromFileName(filePath), shouldLoop)) {
        return 1;
    }
    return serveClientsOneAtATime(fileSource, getFileName(filePath), [&fileSource]() { fileSource.rewindToBeginning(); });
}

/**
 * @brief 摄像头源：采集 + 编码，一次服务一个客户端
 * @param[in] codecName "h264" 或 "h265"
 * @return 1 = 启动失败
 */
static int runSingleClientCameraStream(const char *codecName) {
#ifdef N1_HAS_CAMERA
    EncoderConfig encoderConfig;
    encoderConfig.width = kCameraWidth;
    encoderConfig.height = kCameraHeight;
    encoderConfig.fps = kFramesPerSecond;
    encoderConfig.gop = kCameraGopFrameCount;
    encoderConfig.codingType = strcmp(codecName, "h265") == 0 ? MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
    CameraAccessUnitSource cameraSource;
    if (!cameraSource.open(kCameraDevicePath, encoderConfig)) {
        return 1;
    }
    // 没有客户端时摄像头源没人读：V4L2 的 4 块 buffer 填满后驱动丢新帧，客户端开始看的头几帧是旧画面（推断，影响很小）
    return serveClientsOneAtATime(cameraSource, kCameraStreamName, nullptr);
#else
    LOGE(kTag, "这个程序是在 Mac 上编的，没有摄像头和 MPP（%s）", codecName);
    return 1;
#endif
}

int runM3SingleClientStream(int argc, char **argv) {
    const char *sourceType = argc > 2 ? argv[2] : "file";
    if (strcmp(sourceType, "file") == 0) {
        const char *filePath = argc > 3 ? argv[3] : kDefaultH265FilePath;
        const bool shouldLoop = argc > 4 && strcmp(argv[4], "--loop") == 0;
        return runSingleClientFileStream(filePath, shouldLoop);
    }
    if (strcmp(sourceType, "camera") == 0) {
        return runSingleClientCameraStream(argc > 3 ? argv[3] : "h264");
    }
    LOGE(kTag, "用法：m3 file [文件路径] [--loop] | m3 camera [h264|h265]");
    return 1;
}
