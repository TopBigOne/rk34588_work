# 题 08：RTMP 握手是怎么做的？推流要经过哪些步骤？

> 线：3 传输 ｜ 出自：N12（FFmpeg 推 RTMP）、N14（RootEncoder 推 RTMP）；**N11 手写 RTMP 没做** ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RTMP 跑在 **TCP** 上，默认端口 1935。推流分三段：

**1. 握手**（固定格式，交换 3 组数据）：

| 客户端发 | 服务器发 | 内容 |
|---|---|---|
| C0 + C1 | | C0：1 字节版本号（3）；C1：1536 字节（时间戳 + 随机数） |
| | S0 + S1 + S2 | S0 版本；S1 是服务器的 1536 字节；S2 回显 C1 |
| C2 | | 回显 S1 |

**2. 建连接、建流**（AMF 编码的命令消息）：`connect`（带 app 名）→ `createStream` → `publish`（带流名）。

**3. 发数据**：音视频**消息**被切成 **chunk** 发（默认每块 128 字节，可以用 Set Chunk Size 调大）。视频消息的类型是 9，内容就是 **FLV 的 video tag body**：先发一个 AVC sequence header（SPS/PPS），再一帧一帧发（封装线题 07）。

这些是协议知识：**手写握手和 chunk 的 N11 还没做**。我实际推 RTMP 用的是库：板子上用 FFmpeg libavformat（N12），手机上用 RootEncoder（N14）。

</details>

## 追问三层

<details>
<summary>第 1 层：你用 FFmpeg 推 RTMP 碰到过什么坑？</summary>

`avformat_write_header` 返回 **EINVAL**（Mac 实测）。原因：FLV/RTMP 的 muxer 要知道**宽和高**，我只给了码流，没填 `codecpar->width/height`。

修法：加了一个 SPS 解析器 `h264_sps_parser`，从 SPS 里读出分辨率填进去。单测用的是从板子真实码流里取出来的 SPS。

另一个坑：板子上的 FFmpeg 4.4.1 用的是 librtmp，**不支持 `-listen`**，所以板子当不了 RTMP 服务端，测 RTMP 必须等网线。

</details>

<details>
<summary>第 2 层：推流断了怎么办？</summary>

N12 的 `rtmp_push_worker`：
1. `writeAccessUnit` 失败 → 打日志"推流断了，2 秒后重连"，关掉 publisher；
2. 2 秒后重新 open；
3. 连上后**马上请求一个 IDR**（`onNeedKeyFrame`），并且**丢掉关键帧之前的帧**：播放器要从 IDR 开始才能解，不用等一个 GOP。

N12 Mac 实测：推 RTMP 到 SRS，RTMP 队列 0 丢帧、只连 1 次（没断过）。断线重连这条**没专门测**。

</details>

<details>
<summary>第 3 层：RTMP、HTTP-FLV、WebRTC，延迟分别是多少？</summary>

**我没测过**。N12 M3 的延迟对比（RTMP / RTSP / WebRTC）要网线和 Chrome，还没跑。

常见说法：RTMP 1～3 秒，HTTP-FLV 差不多，WebRTC 几百毫秒。RTMP 慢的主要原因不在协议本身，而在服务器和播放器的缓冲，以及 TCP 重传。面试时要说明这是常见说法。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N12 M3（Mac）推 RTMP 到 SRS | 拉 RTMP 102 帧、RTSP 158 帧（各拉 5 秒），解码 0 报错；队列 0 丢帧、只连 1 次 | N12 `1_实现记录.md` 第 15 行 |
| FFmpeg 推 RTMP 不填宽高 | `avformat_write_header` 返回 EINVAL（Mac） | 同上 第 23 行 |
| N14 JVM 单测推 aaa.264 20 秒 | 600 帧全部发出；ffmpeg 拉 RTMP 154 帧、RTSP 187 帧，0 报错 | N14 `1_实现记录.md` 第 10 行 |
| 手写握手、各协议延迟 | **没做 / 没测** | — |

## 依据

- [N12 1_实现记录.md](../../../../N12_work/n12_webrtc/claude_reference/1_实现记录.md) 第 15 行、第 20～27 行
- [N12 rtmp_push_worker.cpp](../../../../N12_work/n12_webrtc/claude_reference/第32周_N12_M3_延迟对比和弱网/src/pipeline/rtmp_push_worker.cpp) 第 50～75 行
- [N14 1_实现记录.md](../../../../N14_work/n14_android_ipc/claude_reference/1_实现记录.md) 第 10 行、第 18 行（RootEncoder 自己拼 AVC sequence header）

## 容易答错的地方

- 说 RTMP 走 UDP。它走 TCP。
- 握手说成"三次握手"。那是 TCP 的；RTMP 握手是 C0/C1/C2 和 S0/S1/S2。
- 忘了先发 AVC sequence header。
- 把常见的延迟数字当成自己测的。
