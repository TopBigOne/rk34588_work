# 题 04：RTCP 是干什么的？SR、RR、NACK、PLI 各是什么？

> 线：3 传输 ｜ 出自：N12 M2、M3（板上回环） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RTP 只管"送数据"，**RTCP 是它的控制和反馈通道**：收发双方互相报告情况、提要求。常见的包类型（第 2 个字节）：

| PT | 名字 | 谁发 | 干什么 |
|---|---|---|---|
| 200 | **SR** 发送端报告 | 发送端 | 发了多少包和字节；**NTP 时间 ↔ RTP 时间戳**的对应关系 |
| 201 | **RR** 接收端报告 | 接收端 | 丢包率、累计丢包、最大 seq、抖动（jitter） |
| 202 / 203 | SDES / BYE | 都可以 | 描述信息（CNAME）/ 离开 |
| 205 | RTPFB（FMT=1 是 **NACK**） | 接收端 | "seq 为 X 的包丢了，重发一下" |
| 206 | PSFB（FMT=1 是 **PLI**，FMT=4 是 FIR） | 接收端 | "画面坏了，给我一个关键帧" |

**这几个在 NVR 里的作用**：
- RR 的丢包率、抖动 → 发送端据此调码率；
- SR 的时间对应 → 接收端把音频、视频对到同一个时钟上（音画同步）；
- NACK → 补个别丢包；PLI → 补不回来时要 IDR。

N12 实测（板上回环）：PLI → IDR 平均 **45.3 ms**（摄像头源，MPP 下一帧直接出 IDR）；文件源做不出 IDR，要等下一个自然 IDR，平均 **1037 ms**（Mac）。

</details>

## 追问三层

<details>
<summary>第 1 层：NACK 包长什么样？</summary>

N12 的测试接收端是自己拼的（libdatachannel 的接收端不发 NACK）：

```
0x81      ：V=2，FMT=1（通用 NACK）
205       ：PT = RTPFB
长度      ：按 4 字节为单位减 1
发送方 SSRC：接收端随便填
媒体 SSRC ：要重传的是哪一路
FCI 若干项：每项 4 字节 = PID（丢的第一个 seq）+ BLP（后面 16 个 seq 哪些也丢了，按位）
```

一项最多能报 17 个丢包，连续丢包时很省。（`buildNackPacket`，`n12_test_receiver.cpp` 第 115～140 行。）

</details>

<details>
<summary>第 2 层：RTP 和 RTCP 混在一起时怎么区分？</summary>

- 传统 RTSP/UDP：**分两个端口**，RTP 偶数、RTCP 是它加 1；TCP interleaved 用不同的 channel（本线题 01）。
- WebRTC：**同一个端口**（rtcp-mux），靠第 2 个字节区分。RTCP 的 PT 在 192～223（RFC 5761 规定的范围），RTP 的 PT 加上 M 位不会落在这里。

N12 的 `NackRequester` 就是这么判断的：`bytes[1] >= 192 && bytes[1] <= 223` 直接放行当 RTCP。

</details>

<details>
<summary>第 3 层：音画同步为什么要靠 SR？RTP 时间戳不够吗？</summary>

不够。音频、视频是两路 RTP，**时间戳起点都随机，时钟频率也不同**（视频 90kHz，音频常用采样率 48000），彼此没法直接比较。

SR 里同时给出"这一刻的 NTP 绝对时间"和"这一刻对应的 RTP 时间戳"。两路各有一个对应关系，就都能换算到 NTP 时间上，再对齐。

我项目里的音画同步（Day 9 播放器）是读本地 MP4，用容器里的 pts，**没用过 RTCP SR**。这一层是协议知识。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| PLI → IDR（板上，摄像头，High） | 平均 45.3 ms（3 次） | N12 `1_实现记录.md` 第 10 行 |
| PLI → IDR（板上，Baseline） | 32.2 ms | 同上 |
| PLI → 关键帧（Mac，文件源） | 平均 1037 ms | 同上 第 14 行 |
| NACK（板上，丢 5%） | 缺 220 个包，全补回 | 同上 第 11 行 |

## 依据

- [N12 n12_test_receiver.cpp](../../../../N12_work/n12_webrtc/claude_reference/第32周_N12_M3_延迟对比和弱网/test_receiver/n12_test_receiver.cpp) 第 40～140 行
- [N12 1_实现记录.md](../../../../N12_work/n12_webrtc/claude_reference/1_实现记录.md) 第 10～14 行、第 21 行（`requestKeyFrame`）

## 容易答错的地方

- 说"RTCP 是可靠传输"。它也是 UDP，也会丢，只是频率低、包小。
- 把 PLI 和 NACK 混成一个：NACK 要的是**包**，PLI 要的是**关键帧**。
- 说"PLI 之后马上有画面"。发送端要能**立刻编出 IDR**才快；转发文件、转发 IPC 的流时只能等下一个自然 IDR（45 ms 和 1037 ms 就是这个区别）。
