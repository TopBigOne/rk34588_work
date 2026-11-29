#pragma once

#include <string>

#include "common/video_codec.h"
#include "net/http_server.h"
#include "sink/http_flv_hub.h"

// M2、M3 共用的路由：
//   /live.flv    HTTP-FLV 直播
//   /api/time    板子当前墙上时间（JSON），网页用它算"浏览器时钟 - 板子时钟"的差
//   /            网页（webRootDir 里的 index.html、flv_player.html……）
void addLiveFlvRoutes(HttpServer &server, HttpFlvHub &hub, const ParameterSets &parameterSets,
                      const std::string &webRootDir);
