#include "app/m1_signaling_only.h"

#include <cstdint>
#include <vector>

#include "app/app_config.h"
#include "common/file_utils.h"
#include "common/log.h"
#include "common/socket_utils.h"
#include "media/parameter_sets.h"
#include "pipeline/rtsp_server.h"
#include "rtsp/rtsp_session.h"

static const char *const kTag = "M1";

// 说明见 m1_signaling_only.h
int runM1SignalingOnly(const char *filePath) {
    // 第 1 步 读文件开头，找 SPS/PPS（DESCRIBE 回复的 SDP 要用）
    std::vector<uint8_t> fileHeadBytes;
    if (!readFileIntoMemory(filePath, kParameterSetSearchBytes, fileHeadBytes)) {
        return 1;
    }
    StreamDescription streamDescription;
    streamDescription.streamName = getFileName(filePath);
    streamDescription.codec = VideoCodec::H264;
    if (!findParameterSets(streamDescription.codec, fileHeadBytes.data(), fileHeadBytes.size(),
                           streamDescription.parameterSets)) {
        LOGE(kTag, "%s 开头 %zu 字节里找不到 SPS/PPS", filePath, fileHeadBytes.size());
        return 1;
    }
    // SPS 第 1～3 字节就是 SDP 里 profile-level-id 的三个字节，打出来方便对照
    const std::vector<uint8_t> &sps = streamDescription.parameterSets.sps;
    LOGI(kTag, "SPS %zu 字节（profile_idc=%d，constraint=0x%02X，level_idc=%d），PPS %zu 字节", sps.size(),
         sps.size() > 3 ? sps[1] : -1, sps.size() > 3 ? sps[2] : 0, sps.size() > 3 ? sps[3] : -1,
         streamDescription.parameterSets.pps.size());

    // 第 2 步 监听。客户端断开后 send 会触发 SIGPIPE，默认动作是杀掉整个进程，先忽略掉
    ignoreSigpipe();
    RtspServer server;
    if (!server.listenOnPort(kRtspPort)) {
        return 1;
    }
    LOGI(kTag, "等客户端：ffplay -v debug -rtsp_transport tcp rtsp://localhost:%u/%s", kRtspPort,
         streamDescription.streamName.c_str());

    // 第 3 步 一次只服务一个连接：accept → 跑完这个会话 → 回去 accept
    while (true) {
        const int clientSocketFd = server.acceptClient();
        if (clientSocketFd < 0) {
            continue;
        }
        static const std::vector<AccessUnit> kNoAccessUnits; // m1 不发数据：给会话一个空的帧列表
        RtspSession session(clientSocketFd, streamDescription, kNoAccessUnits); // 接管 fd，析构时 close
        session.runRequestLoop();
        LOGI(kTag, "连接结束，回去等下一个客户端");
    }
    return 0;
}
