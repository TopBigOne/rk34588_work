# ZLMediaKit 是什么、怎么用

> 够用线：**会用就行，不读源码**。能起服务、会写推拉流地址、知道端口、N9 时会配和 WVP 对接的几项、出问题会看日志。
> 文中命令 2026-12-01 在 Mac（OrbStack docker、ffmpeg 4.4）上实际跑过，结果写在每一步下面。

## 1. 它是什么

ZLMediaKit（简称 ZLM）是一个用 C++ 写的**流媒体服务器**，开源。它是一个单独运行的服务进程，等推流端和拉流端连上来：

```
推流端 ──推一路流──▶  ZLMediaKit  ──同一路流──▶ 拉流端（可以有多个）
(板子 / ffmpeg)       (转发、转协议)            (VLC / 浏览器 / NVR 程序)
```

它最大的特点是**自动转协议**：用 RTSP 推进去一路流，不用做任何配置，RTMP、HTTP-FLV、HLS、WebRTC 都能拉出来，反过来也一样。

### 打个比方：和 Android 开发里的东西对应

| Android / Web 那一套 | 音视频这一套 | 在本项目里 |
|---|---|---|
| OkHttp：**客户端库**，链接进 App，由 App 调用 | libavformat（FFmpeg）：**客户端库**，程序调它拉流、推流 | N3、N5 已经在用 |
| Nginx / Tomcat：**服务器**，等请求进来 | ZLMediaKit / SRS：**流媒体服务器**，等推流、拉流进来 | Mac 上用 docker 跑 |
| Postman / 浏览器：调试工具 | ffmpeg / ffplay / VLC：推流、拉流的调试工具 | 验证用 |

所以 ZLM 不是 OkHttp，更像后端的 Nginx：只关心地址、端口、URL 怎么写，不关心内部怎么实现。

## 2. 在本项目里用在哪

| 阶段 | 怎么用 |
|---|---|
| **N9 GB28181** | 必须用。WVP-PRO 管 SIP 信令（注册、心跳、点播），ZLM 负责接收板子推上来的 PS 流。已经用 docker 跑起来了，参数见 `claude_reference/第36周_N9_M1M2_国标平台和注册/platform/平台参数.md` |
| N3 / N5 拉流 | 继续用 SRS，不换 |
| N11 RTMP | 计划里用 MediaMTX，不用 ZLM |
| 源码 | `/Users/dev/Documents/AV/third_lib/ZLMediaKit`（master `edb4e002`，2026-11-30，子模块没拉）。只在被某个协议细节卡住时翻对应目录（`src/Rtsp/`、`src/Rtp/`） |

## 3. URL 怎么写

```
协议://服务器地址:端口/应用名/流名
```

- **应用名（app）**、**流名（stream）**都是推流时自己起的名字，比如 `live/test`。拉流时写同一个 app 和 stream，就能拉到这一路
- 同一路流在不同协议下的地址（`live/test`，端口按第 5 节的映射）：

| 协议 | 地址 | 说明 |
|---|---|---|
| RTSP | `rtsp://127.0.0.1:8554/live/test` | 能推也能拉 |
| RTMP | `rtmp://127.0.0.1:1936/live/test` | 能推也能拉 |
| HTTP-FLV | `http://127.0.0.1:8080/live/test.live.flv` | 只能拉，流名后面加 `.live.flv` |
| HLS | `http://127.0.0.1:8080/live/test/hls.m3u8` | 只能拉，延迟大（几秒），浏览器能直接放 |

## 4. 默认端口

在 `conf/config.ini` 里，容器内用的就是这些：

| 协议 | 端口 | 用途 |
|---|---|---|
| RTSP | 554 | RTSP 推拉流 |
| RTMP | 1935 | RTMP 推拉流 |
| HTTP | 80 | HTTP-FLV、HLS、管理接口（`/index/api/...`） |
| WebRTC | 8000（UDP） | WebRTC |
| RTP 接收 | 10000 | **GB28181 设备推 PS 流就推到这里** |
| SRT | 9000 | SRT（用不到） |

⚠️ **N9 平台里的 ZLM 端口改过**（WVP 的 docker compose 配的）：RTMP `10001`，RTP 收流 `10003`，RTSP `10004`，HTTP 不映射到 Mac。以 `平台参数.md` 为准。

## 5. 动手试一下（5 分钟）

在 Mac 上另起一个**独立的** ZLM 容器来试，不要用 N9 平台里的那个（原因见第 6 节）。

### 第 1 步 起服务器

```bash
# docker run：用官方镜像起一个容器，不用自己编译
#   -d            后台运行
#   --name        容器名，删除的时候用
#   -p 主机端口:容器端口   把容器里的端口映射到 Mac 上
#                 主机端口换成 8554 / 1936 / 8080，是为了避开 N9 平台和 1024 以下的端口
docker run -d --name zlm-try -p 8554:554 -p 1936:1935 -p 8080:80 zlmediakit/zlmediakit:master
```

### 第 2 步 推一路流进去

```bash
# -re                  按文件原来的帧率读（不加的话会一下子全部推完）
# -stream_loop -1      无限循环
# -c copy              不重新编码，原样转发
# -f rtsp              输出格式是 RTSP
# -rtsp_transport tcp  RTP 数据走 TCP（和信令同一个连接）。Mac 上用 docker 时必须加，原因见下面
ffmpeg -re -stream_loop -1 -i test.mp4 -c copy -f rtsp -rtsp_transport tcp rtsp://127.0.0.1:8554/live/test
```

**实测（2026-12-01）**：
- 不加 `-rtsp_transport tcp`：ffmpeg 报 `av_interleaved_write_frame(): Broken pipe`，推流断掉
- 加了以后，ZLM 日志里出现 `媒体注册:rtsp://__defaultVhost__/live/test`，推流成功

**为什么要加 TCP**：RTSP 默认让 RTP 走 UDP，而且端口是临时协商的（日志里是 `got port from pool:33754-33755`）。docker 只映射了 554 这一个 TCP 端口，这些 UDP 端口在 Mac 上收不到。改成 TCP 后，RTP 数据和 RTSP 信令共用 554 这一条连接，就不用另外映射端口了。这是 Mac 上 docker 的问题，板子直接连真实 IP 的服务器时，不加也行。

### 第 3 步 用四种协议拉出来

```bash
# ffprobe 只看流的信息（编码、分辨率），不播放；想看画面，把 ffprobe 换成 ffplay
ffprobe -rtsp_transport tcp rtsp://127.0.0.1:8554/live/test
ffprobe rtmp://127.0.0.1:1936/live/test
ffprobe http://127.0.0.1:8080/live/test.live.flv
ffprobe http://127.0.0.1:8080/live/test/hls.m3u8
```

**实测（2026-12-01）**：推进去的是 640x480、25fps 的 H.264（**没有音频**），四个地址拉出来都是：

```
codec_name=h264|width=640|height=480
codec_name=aac
```

- 四种协议都能拉到同一路流，说明 ZLM 自动转了协议
- **多出来一路 AAC**：ZLM 默认会补一路静音音频（`config.ini` 里 `add_mute_audio=1`，实测核对过）。目的是兼容某些只有音视频都齐了才能放的播放器。拉流程序里要知道这一路是补出来的，不要当成真的声音

RTSP 拉流也要加 `-rtsp_transport tcp`，原因和推流一样。不加的话，实测 ZLM 等了 61 秒，然后报 `rtp over udp player timeout` 并断开。

### 第 4 步 收尾

```bash
docker rm -f zlm-try    # 停掉并删除容器（rm -f = 运行中也强制删）
```

### 板子推流

按项目约定走 USB：在 Mac 上执行 `adb reverse tcp:8554 tcp:8554`，把板子上的 8554 端口转到 Mac 的 8554。这样板子上的推流地址照样写 `rtsp://127.0.0.1:8554/live/test`。（推断，没上板试过）

## 6. 为什么不能往 N9 平台里的 ZLM 随便推

**实测（2026-12-01）**：往平台 ZLM 的 RTSP 端口推，返回 `ANNOUNCE failed: 401 Unauthorized`。

**原因（推断，没细查）**：平台 ZLM 的配置里开了 hook（`[hook] enable=1`，`on_publish=http://polaris-wvp:18978/index/hook/on_publish`）。有人推流时，ZLM 会先拿这个地址去问 WVP“准不准推”，WVP 不认识这路流，就拒了。

**hook 是什么**：ZLM 在发生事件（有人推流、有人播放、流断了……）时，调用你配置的 HTTP 地址，问业务服务器怎么处理。WVP 就是靠 hook 知道“设备的流已经到了”的。N9 够用线：知道有这个机制，日志里看到 hook 相关的报错知道去 WVP 那边查。

## 7. 出问题时怎么查

| 现象 | 先看什么 |
|---|---|
| 推流失败 | `docker logs zlm-try`，看有没有 `媒体注册`；401 是鉴权或 hook 拒了 |
| 推流成功但拉不到（404 Stream Not Found） | app、stream 名是不是写错了；推流是不是已经断了 |
| RTSP 卡住、过一分钟断开 | 是不是走了 UDP，加 `-rtsp_transport tcp` |
| 看当前有哪些流 | `curl "http://127.0.0.1:8080/index/api/getMediaList?secret=<config.ini 里的 secret>"`；secret 不对会返回 `Please login first` |

## 8. 其他流媒体服务器

用法都差不多：起服务，推一路流进去，按 URL 拉出来。不同的主要是支持哪些协议。

| 名字 | 特点 | 本项目 |
|---|---|---|
| ZLMediaKit | 协议最全，支持 GB28181 | N9 |
| SRS | 文档好，适合直播、WebRTC | N3、N5 |
| MediaMTX | Go 写的，一个可执行文件，不用配置 | N11 |
| Nginx + nginx-rtmp-module、Janus、mediasoup、LiveKit、Wowza | 分别偏 RTMP、WebRTC 网关、多人会议、商业 | 知道名字即可 |
