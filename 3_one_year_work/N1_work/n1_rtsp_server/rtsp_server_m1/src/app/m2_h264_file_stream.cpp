#include "app/m2_h264_file_stream.h"

#include <cstdint>
#include <vector>

#include "app/app_config.h"
#include "common/file_utils.h"
#include "common/log.h"
#include "common/socket_utils.h"
#include "media/access_unit.h"
#include "media/annexb_nal_splitter.h"
#include "media/parameter_sets.h"
#include "pipeline/rtsp_server.h"
#include "rtsp/rtsp_session.h"

static const char *const kTag = "M2";

// 说明见 m2_h264_file_stream.h
int runM2H264FileStream(const char *filePath) {
    // 第 1 步 整个文件读进内存（aaa.264 是 58 MB）。第 3 个参数 0 = 不限大小，读完整个文件
    //   accessUnits 里的 NAL 是拷贝出来的，不依赖 fileBytes；但 nals（NalView）指向 fileBytes，fileBytes 要活到分帧之后
    std::vector<uint8_t> fileBytes;
    if (!readFileIntoMemory(filePath, 0, fileBytes)) {
        return 1;
    }

    // 第 2 步 切 NAL → 分组成帧 → 找 SPS/PPS。
    //   发送时以帧为单位：同一帧的 NAL 共用一个 RTP 时间戳，帧的最后一个包 M=1；SPS/PPS 进 DESCRIBE 的 SDP
    std::vector<NalView> nals;
    splitAnnexBNals(fileBytes.data(), fileBytes.size(), nals);
    std::vector<AccessUnit> accessUnits;
    groupNalsIntoAccessUnits(VideoCodec::H264, nals, accessUnits);
    int keyFrameCount = 0;
    for (const AccessUnit &accessUnit : accessUnits) {
        keyFrameCount += accessUnit.isKeyFrame ? 1 : 0;
    }
    LOGI(kTag, "%zu 个 NAL，分成 %zu 帧，其中关键帧 %d 个；按 %d fps 发预计 %.1f 秒", nals.size(), accessUnits.size(),
         keyFrameCount, kFramesPerSecond, static_cast<double>(accessUnits.size()) / kFramesPerSecond);

    StreamDescription streamDescription;
    streamDescription.streamName = getFileName(filePath);
    streamDescription.codec = VideoCodec::H264;
    if (!findParameterSets(streamDescription.codec, fileBytes.data(), fileBytes.size(),
                           streamDescription.parameterSets)) {
        LOGE(kTag, "%s 里找不到 SPS/PPS", filePath);
        return 1;
    }

    // 第 3 步 监听，一次服务一个客户端（多客户端是 M4）。
    //   客户端断开后 send 会触发 SIGPIPE，默认动作是杀掉整个进程，先忽略掉，让 send 返回 -1（EPIPE）
    ignoreSigpipe();
    RtspServer server;
    if (!server.listenOnPort(kRtspPort)) {
        return 1;
    }
    LOGI(kTag, "等客户端：ffplay -rtsp_transport tcp rtsp://localhost:%u/%s", kRtspPort,
         streamDescription.streamName.c_str());
    while (true) {
        const int clientSocketFd = server.acceptClient();
        if (clientSocketFd < 0) {
            continue;
        }
        // session 接管 fd；runRequestLoop 阻塞到会话结束（文件发完、TEARDOWN 或客户端断开），
        // 出了这个作用域 session 析构：先停发送线程，再 close fd
        RtspSession session(clientSocketFd, streamDescription, accessUnits);
        session.runRequestLoop();
        LOGI(kTag, "连接结束，回去等下一个客户端");
    }
    return 0;
}
