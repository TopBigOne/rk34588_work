#include "app/m3_http_flv_and_hls.h"

#include "app/app_config.h"
#include "app/http_routes.h"
#include "app/live_source_loop.h"
#include "common/log.h"
#include "sink/hls_segmenter.h"
#include "sink/http_flv_hub.h"
#include "source/file_access_unit_source.h"

static const char *const kTag = "M3";

int runM3HttpFlvAndHls(const std::string &inputFilePath, const std::string &webRootDir, int maxDurationSeconds,
                       int segmentDurationMs, const std::string &hlsOutputDir) {
    FileAccessUnitSource source;
    if (!source.open(inputFilePath, kSourceFps, true)) {
        return 1;
    }
    HlsSegmenter segmenter;
    if (!segmenter.open(hlsOutputDir, source.getParameterSets(), segmentDurationMs, kHlsWindowSegmentCount)) {
        return 1;
    }
    HttpFlvHub hub(kSessionQueueCapacity);
    HttpServer server;
    addLiveFlvRoutes(server, hub, source.getParameterSets(), webRootDir);
    server.addRoute("/hls/", makeStaticFileHandler("/hls/", hlsOutputDir));
    if (!server.start(kHttpPort)) {
        return 1;
    }
    LOGI(kTag, "HTTP-FLV：http://localhost:%d/live.flv  HLS：http://localhost:%d/hls/live.m3u8  网页：http://localhost:%d/",
         kHttpPort, kHttpPort, kHttpPort);

    bool isSegmenterOk = true;
    const int ret = runLiveSourceLoop(
        source, kSourceFps, maxDurationSeconds,
        [&hub, &segmenter, &isSegmenterOk](const SharedTimedAccessUnit &timedUnitPtr) {
            hub.publish(timedUnitPtr); // 先给 HTTP-FLV（只是入队，很快）
            // 写 /tmp（tmpfs，内存里），在采集线程里直接写，不另开线程（推断：每帧 < 1 ms，上板时看日志里的帧数是否跟得上 30 fps）
            if (isSegmenterOk && !segmenter.writeAccessUnit(*timedUnitPtr)) {
                LOGE(kTag, "HLS 写失败，之后只出 HTTP-FLV");
                isSegmenterOk = false;
            }
        },
        [&hub, &server, &segmenter](int64_t frameCount) {
            LOGI(kTag, "已出 %lld 帧，HLS 分片 %d 个，HTTP-FLV 客户端 %d 个，连接 %d 个",
                 static_cast<long long>(frameCount), segmenter.getFinishedSegmentCount(), hub.getSessionCount(),
                 server.getActiveConnectionCount());
        });

    hub.abortAllSessions();
    server.stop();
    segmenter.close();
    return ret;
}
