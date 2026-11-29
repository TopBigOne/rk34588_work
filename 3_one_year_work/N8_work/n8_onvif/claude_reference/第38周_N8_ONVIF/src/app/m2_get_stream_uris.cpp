#include "app/m2_get_stream_uris.h"

#include <cstdio>

#include "app/app_config.h"
#include "common/log.h"
#include "onvif/onvif_media_client.h"
#include "stream/rtsp_stream_probe.h"

static const char *kTag = "M2";

int runM2GetStreamUris(const M2Options &options) {
    LOGI(kTag, "===== M2：拿 RTSP 地址（用户 %s%s）=====", options.userName.c_str(),
         options.clockSkewSeconds != 0 ? "，故障注入：Created 故意偏移" : "");
    const std::vector<DiscoveredStream> streams = discoverAllStreamUris(
        options.userName, options.password, options.probeWaitMs, options.probeTargetAddress, options.clockSkewSeconds);
    if (streams.empty()) {
        LOGE(kTag, "一个 RTSP 地址都没拿到");
        return 1;
    }

    // 第 1 步 打印，写成 NVR 能读的通道配置：每行 “通道名 rtsp://用户:密码@...”
    FILE *channelsFile = std::fopen(kChannelsFilePath, "w");
    for (size_t streamIndex = 0; streamIndex < streams.size(); ++streamIndex) {
        const DiscoveredStream &stream = streams[streamIndex];
        LOGI(kTag, "  %s %s %s %dx%d %s", stream.device.ipAddress.c_str(), stream.profile.profileToken.c_str(),
             stream.profile.encodingName.c_str(), stream.profile.width, stream.profile.height, stream.profile.rtspUrl.c_str());
        if (channelsFile) {
            std::fprintf(channelsFile, "onvif_%zu_%s %s\n", streamIndex, stream.profile.profileName.c_str(),
                         makeRtspUrlWithCredentials(stream.profile.rtspUrl, options.userName, options.password).c_str());
        }
    }
    if (channelsFile) {
        std::fclose(channelsFile);
        LOGI(kTag, "通道配置写到 %s", kChannelsFilePath);
    }

    // 第 2 步 拉第一个地址检查能不能用（RTSP 自己的鉴权用 URL 里的账号）
    if (!options.shouldProbeStream) {
        return 0;
    }
    const std::string firstUrl = makeRtspUrlWithCredentials(streams.front().profile.rtspUrl, options.userName, options.password);
    RtspStreamInfo streamInfo;
    if (!probeRtspStream(firstUrl, kStreamProbePacketCount, streamInfo)) {
        LOGE(kTag, "拉流失败：%s", firstUrl.c_str());
        return 1;
    }
    LOGI(kTag, "拉流成功：%s %dx%d，打开用了 %.0f ms，读了 %d 个包（关键帧 %d）", streamInfo.codecName.c_str(),
         streamInfo.width, streamInfo.height, streamInfo.openMs, streamInfo.readPacketCount, streamInfo.keyFrameCount);
    return 0;
}
