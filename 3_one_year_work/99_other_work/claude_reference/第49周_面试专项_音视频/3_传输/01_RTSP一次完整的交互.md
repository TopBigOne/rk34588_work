# 题 01：RTSP 一次完整的交互是什么样的？RTP 走 UDP 还是 TCP？

> 线：3 传输 ｜ 出自：N5、N8（用 libavformat 拉流；N1、N2 手写 RTSP **跳过了**） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RTSP 是**控制**协议，长得像 HTTP（文本、请求行 + 头 + 状态码），默认端口 554。它本身不传视频，视频走 RTP。拉流一次完整的交互：

| 步骤 | 干什么 | 回来什么 |
|---|---|---|
| OPTIONS | 问服务器支持哪些方法 | `Public: DESCRIBE, SETUP, PLAY…` |
| DESCRIBE | 要这路流的描述 | **SDP**：有几路（视频/音频）、编码、PT、参数集 |
| SETUP | 每一路 track 发一次，协商怎么传 | `Transport:` 头 + `Session:` 号 |
| PLAY | 开始发 | 之后 RTP 包源源不断过来 |
| TEARDOWN | 结束 | 释放会话 |

推流方向（往服务器推）是 ANNOUNCE（带上 SDP）→ SETUP → RECORD。

**UDP 还是 TCP**：SETUP 时在 `Transport` 里选。
- **UDP**：`client_port=5000-5001`，RTP 用偶数端口，RTCP 用奇数端口。延迟低，丢了就丢了。
- **TCP interleaved**：`interleaved=0-1`，RTP 包夹在 RTSP 那条 TCP 连接里传。能穿防火墙、不丢包，但丢包会变成重传，延迟会抖。

我的 NVR（N5）用的是 **TCP**：`rtsp_transport=tcp`。这个协议我没手写，按计划"RTSP 会用就行"，直接用 libavformat 拉流。

</details>

## 追问三层

<details>
<summary>第 1 层：TCP interleaved 时，RTP 包和 RTSP 文本混在一条连接里，怎么分开？</summary>

每个 RTP/RTCP 包前面加 4 字节：

```
'$'（0x24） | channel（1 字节） | 长度（2 字节，大端） | RTP 或 RTCP 包
```

channel 就是 SETUP 时 `interleaved=0-1` 里的数字：0 是这一路的 RTP，1 是它的 RTCP。读到 `$` 开头就按长度取一个包，否则就是 RTSP 文本应答。

**为什么 N5 选 TCP**：
1. 板子没网线，只能走 USB。adb 只能转发 TCP（N12 实测 adbd 不支持 `adb reverse`，只能用 `adb forward`），UDP 根本过不去；
2. 真实项目里 IPC 和 NVR 中间常有 NAT、防火墙，TCP 更容易通。

代价：网络差的时候，TCP 重传会让帧整体往后推，延迟变大；UDP 则是花屏。NVR 录像宁可晚一点也不要花，所以 TCP 更合适。（这是选择理由，不是实测对比。）

</details>

<details>
<summary>第 2 层：DESCRIBE 回来的 SDP 里，NVR 最关心哪几行？</summary>

```
m=video 0 RTP/AVP 96
a=rtpmap:96 H264/90000
a=fmtp:96 packetization-mode=1;profile-level-id=...;sprop-parameter-sets=Z0Ia...,aM4...
a=control:trackID=0
```

- `rtpmap`：PT 96 是 H.264，时钟 90kHz（封装线题 08）；
- `packetization-mode=1`：允许 FU-A 分片（本线题 03）；
- `sprop-parameter-sets`：base64 编码的 SPS、PPS。**有的源只在这里给参数集，码流里不带**。N5 就踩过这个坑：MPP 一帧都解不出来，后来在第一个关键帧前补上（编解码线题 03）；
- `control`：SETUP 时用的地址。

</details>

<details>
<summary>第 3 层：拉流卡住、对方没反应时，程序会不会一直挂着？</summary>

会，所以一定要设超时。N5 用的是 FFmpeg 4.4 的选项：

| 选项 | 意思 | N5 的值 |
|---|---|---|
| `stimeout` | socket 读写超时（微秒） | 5 秒 |
| `timeout` | **监听模式**下等对方连上来的时间（秒），和上面那个不是一回事 | 3 秒 |
| `analyzeduration` | 开头探测码流参数花多久 | 1 秒 |

`timeout` 和 `stimeout` 在 FFmpeg 4.4 里含义不同，很容易设错（代码注释里专门写了）。

另外板子没网线，N5 最后改成**板子当 RTSP 服务端**（`rtsp_flags=listen`），Mac 经 `adb forward` 把 4 路 RTSP 推进来。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N5 4 路上板（USB，板子 listen） | 收到 = 解出，0 丢帧；ch2 断 20 秒，恢复约 1.2 秒 | N5 `1_实现记录.md` 第 33～35 行、第 46 行 |
| N8 用 libavformat 拉 SRS（Mac） | h264 1920x1080，拉到 60 个包 | N8 `1_实现记录.md` 第 11 行 |
| 手写 RTSP 信令 | **没写**（N1、N2 跳过） | — |

## 依据

- [N5 ffmpeg_frame_source.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第22周_N5_M4_24小时稳定性/src/source/ffmpeg_frame_source.cpp) 第 37～48 行
- [N5 1_实现记录.md](../../../../N5_work/n5_mini_nvr/claude_reference/1_实现记录.md) 第 30～46 行
- [N8 1_实现记录.md](../../../../N8_work/n8_onvif/claude_reference/1_实现记录.md) 第 18 行：`rtsp_transport=tcp`、`stimeout=5000000`

## 容易答错的地方

- 说"RTSP 传视频"。RTSP 只管控制，视频走 RTP。
- SETUP 只发一次。不对：**每个 track 发一次**（有音频就是两次）。
- 说自己"手写过 RTSP"。我没写过，面试时照实说用的是 libavformat，讲清楚为什么跳过、知道到哪一层。
