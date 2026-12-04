# 题 07：FLV 的结构是什么？HTTP-FLV 是怎么实现"直播"的？

> 线：2 封装（也涉及传输） ｜ 出自：N7 M1、M2（第 33 周，**已上板，curl 验证**） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

**FLV 结构**很简单：

1. **FLV header**（9 字节）：`46 4C 56`（"FLV"）、版本 `01`、标志位（`01` = 只有视频，`05` = 音视频都有）、header 长度 `00 00 00 09`。
2. 然后是一串 **tag**，每个 tag 前面有 4 字节的 "PreviousTagSize"（上一个 tag 的大小）。tag 有三种：
   - **script tag**：元数据（onMetaData：宽、高、帧率……）
   - **video tag**：第一个是 AVC sequence header（就是 avcC，装 SPS/PPS），之后每个 tag 装一帧（AVCC 格式）
   - **audio tag**

**HTTP-FLV**：客户端发一个普通的 HTTP GET，服务器回 200，然后**不关连接**，用 `Transfer-Encoding: chunked` 一直往下发 FLV 数据：先发 header 和 sequence header，再从**最近的关键帧**开始持续发 tag。

N7 板上实测：3 个 curl 同时拉 6 秒，每个收到 171 帧；响应头是 `Transfer-Encoding: chunked`；数据开头是 `46 4c 56 01 01 00 00 00 09`；解码无报错。

</details>

## 追问三层

<details>
<summary>第 1 层：新客户端连上来，为什么要从关键帧开始发？</summary>

和解码的道理一样（编解码线题 08）：从 P 帧开始，客户端解不出来，会花屏或者黑屏，直到下一个 IDR。

所以服务器要：
1. 先发 FLV header + script tag + **AVC sequence header**（不然客户端不知道 SPS/PPS）；
2. 再从**当前或下一个关键帧**开始发视频 tag。

N7 的做法是第 2 种里的"等下一个"：前面的 P 帧直接跳过，等到第一个关键帧才开始发，并打一行日志"第一个关键帧，前面跳过 N 帧"（`http_flv_session.cpp` 第 28～50 行）。所以首屏最多要等一个 GOP（测试码流 GOP 30，就是 1 秒）。

想让首屏更快，可以缓存"最近一个 GOP"，新客户端连上来先把这个 GOP 一口气发过去（GOP 缓存，SRS、ZLM 都有）。代价是首屏画面比直播慢一个 GOP 的时间。N7 **没做**。

</details>

<details>
<summary>第 2 层：多个客户端时怎么设计？一个客户端很慢怎么办？</summary>

N7 的设计（`HttpFlvHub`）：

- 一个源，多个客户端，每个客户端一个发送队列；
- 源每出一帧，就放进每个客户端的队列，各自的线程往 socket 写；
- **慢客户端不能拖住源和别的客户端**：push 永远不阻塞；某个客户端的队列满了，就**清空它的队列，丢帧直到下一个关键帧**（`pipeline/access_unit_queue.h` 第 13～14 行的注释），和系统线题 08 的码流队列是同一个思路。

实测：3 个客户端时 CPU 3.7%（单核 = 100%），0 个客户端时 0.0%；客户端断开后服务照常跑，队列丢帧 0。

</details>

<details>
<summary>第 3 层：HTTP-FLV 和 RTMP 是什么关系？</summary>

两者用的是**同一种 FLV tag 格式**：

- **RTMP**：在 TCP 上跑的专用协议，有握手、chunk 分块、消息类型，主要用来**推流**（主播 → 服务器）。
- **HTTP-FLV**：直接用 HTTP 发 FLV 文件格式的数据，主要用来**拉流播放**（服务器 → 观众），走 80/443 端口，防火墙友好，浏览器能用 flv.js / mpegts.js 播。

所以常见的架构是：RTMP 推上去，HTTP-FLV 拉下来，服务器只需要转发 tag，不用转封装。

（RTMP 握手的细节属于 N11，还没写代码。）

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| M1 FLV 文件（板上） | 300 帧，ffprobe `h264,1920,1080,300`，和 Mac 生成的 md5 一样 | N7 `1_实现记录.md` 第 8 行 |
| M2 HTTP-FLV（板上） | 3 个 curl 各 171 帧；chunked；开头 `46 4c 56 01 01 00 00 00 09` | 同上 第 9 行 |
| CPU | 0 个客户端 0.0%，3 个客户端 3.7% | 同上 第 10 行 |
| 浏览器播放、延迟 | **还没看** | 同上 第 21～24 行 |

## 依据

- [N7 1_实现记录.md](../../../../N7_work/n7_http_flv_hls/claude_reference/1_实现记录.md) 第 3～10 行
- N7 `net/http_server.h`：`sendHttpChunk`

## 容易答错的地方

- 忘了 AVC sequence header：客户端拿不到 SPS/PPS，一帧都解不出来。
- 说"HTTP-FLV 是 RTMP over HTTP"。不是：它只是用 HTTP 传 FLV 格式的数据，和 RTMP 协议没关系，只是 tag 格式一样。
- 把 header 里的 `01` 说成"有音频"。`01` 是只有视频，`04` 是只有音频，`05` 是都有。
