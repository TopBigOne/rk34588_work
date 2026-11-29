#include "app/http_routes.h"

#include "common/log.h"
#include "common/time_utils.h"
#include "sink/http_flv_session.h"

static const char *const kTag = "Routes";

void addLiveFlvRoutes(HttpServer &server, HttpFlvHub &hub, const ParameterSets &parameterSets,
                      const std::string &webRootDir) {
    // parameterSets 按引用捕获：它属于 source，source 活得比 server 长（runM2/runM3 里先 stop server 再析构 source）
    server.addRoute("/live.flv", [&hub, &parameterSets](const HttpRequest &, TcpSocket &clientSocket) {
        AccessUnitQueue *sessionQueue = hub.registerSession();
        LOGI(kTag, "HTTP-FLV 客户端连上，现在 %d 个", hub.getSessionCount());
        HttpFlvSession session;
        session.runUntilDisconnected(clientSocket, *sessionQueue, parameterSets);
        hub.unregisterSession(sessionQueue);
        LOGI(kTag, "HTTP-FLV 客户端断开，还剩 %d 个", hub.getSessionCount());
    });
    server.addRoute("/api/time", [](const HttpRequest &, TcpSocket &clientSocket) {
        const std::string body = "{\"boardTimeMs\":" + std::to_string(getUnixTimeMs()) + "}";
        sendHttpTextResponse(clientSocket, 200, "application/json", body);
    });
    server.addRoute("/", makeStaticFileHandler("/", webRootDir));
}
