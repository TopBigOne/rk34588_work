#include "app/m2_http_flv_live.h"

#include "app/app_config.h"
#include "app/http_routes.h"
#include "app/live_source_loop.h"
#include "common/log.h"
#include "sink/http_flv_hub.h"
#include "source/file_access_unit_source.h"

static const char *const kTag = "M2";

int runM2HttpFlvLive(const std::string &inputFilePath, const std::string &webRootDir, int maxDurationSeconds) {
    FileAccessUnitSource source;
    if (!source.open(inputFilePath, kSourceFps, true)) {
        return 1;
    }
    HttpFlvHub hub(kSessionQueueCapacity);
    HttpServer server;
    addLiveFlvRoutes(server, hub, source.getParameterSets(), webRootDir);
    if (!server.start(kHttpPort)) {
        return 1;
    }
    LOGI(kTag, "浏览器打开 http://localhost:%d/ （板子上先 adb forward tcp:%d tcp:%d）", kHttpPort, kHttpPort,
         kHttpPort);

    const int ret = runLiveSourceLoop(
        source, kSourceFps, maxDurationSeconds,
        [&hub](const SharedTimedAccessUnit &timedUnitPtr) { hub.publish(timedUnitPtr); },
        [&hub, &server](int64_t frameCount) {
            LOGI(kTag, "已出 %lld 帧，HTTP-FLV 客户端 %d 个，连接 %d 个", static_cast<long long>(frameCount),
                 hub.getSessionCount(), server.getActiveConnectionCount());
        });

    // 退出顺序：先叫停所有会话（它们的 pop 返回 Aborted）→ 再停 server（join 连接线程）→ source 最后析构
    hub.abortAllSessions();
    server.stop();
    return ret;
}
