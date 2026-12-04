# 题 03：H.264 的大 NAL 怎么用 RTP 发？FU-A 怎么分片和重组？

> 线：3 传输 ｜ 出自：N12 M2（libdatachannel 打包，**我没手写 FU-A**；N1、N2 跳过） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RFC 6184 规定 H.264 有三种常用打包方式，靠 RTP 载荷**第一个字节的低 5 位（type）**区分：

| type | 方式 | 用在哪 |
|---|---|---|
| 1～23 | **单 NAL**：一个包装一个完整 NAL | 小的 P 帧、SPS、PPS |
| 24 | **STAP-A**：一个包装多个小 NAL | 把 SPS + PPS 合在一个包里 |
| 28 | **FU-A**：一个大 NAL 拆成多个包 | 1080p 的 I 帧（几十 KB，远超 1400 字节） |

**FU-A 分片**：去掉原 NAL 的 1 字节头，载荷按大小切开，每片前面加 2 字节：

```
FU indicator：F | NRI（照抄原 NAL 头） | type = 28
FU header  ：S（第一片=1） | E（最后一片=1） | R=0 | 原 NAL 的 type
```

**重组**：看到 S=1 开始一个新 NAL，按 seq 顺序把载荷接起来，E=1 时结束。原 NAL 头要还原：`(indicator & 0xE0) | (header & 0x1F)`，前面加上起始码就能送解码器。

SDP 里要写 `packetization-mode=1` 才允许用 FU-A（N12 `sdp_text.cpp` 第 203 行）。

</details>

## 追问三层

<details>
<summary>第 1 层：FU-A 的一片丢了，会怎样？</summary>

整个 NAL 都不能用了：中间缺一段，拼出来的字节是错的，解码会花屏或者报错。正确做法：
1. 发现 seq 断了（缺包），这个 NAL 直接**丢掉**，不要把残缺的数据送给解码器；
2. 先发 NACK 要重传（本线题 05）；
3. 补不回来，就发 PLI 要关键帧，或者等下一个 IDR（编解码线题 08）。

N12 还碰到一个更隐蔽的坑：重传包**补回来了，但到晚了**，解码反而报错（本线题 06）。

</details>

<details>
<summary>第 2 层：H.265 也用 FU-A 吗？</summary>

H.265（RFC 7798）思路一样，但 NAL 头是 **2 字节**：
- 分片的 type 是 **49**（叫 FU），分片头 1 字节：S、E、原 NAL type（6 位）；
- 聚合包的 type 是 48（AP），对应 H.264 的 STAP-A。

所以 H.264、H.265 的拆包器不能共用：type 的位置和位数都不一样。（这是协议知识，我**没写过** H.265 的 RTP 打包。）

</details>

<details>
<summary>第 3 层：你说你没手写过，那你项目里是谁做的？你怎么确认它对？</summary>

- N12（WebRTC）：发送端用 libdatachannel 的 `H264RtpPacketizer`（按起始码切 NAL，大 NAL 用 FU-A 分片，加 RTP 头）；接收端用它的 depacketizer 拆回来。
- N5（RTSP 拉流）：libavformat 内部拆包，交出来的已经是完整的帧。

确认的办法是**端到端**：板上回环，摄像头编 296 帧 1080p High，接收端拆包后用 ffmpeg 解码，0 报错。I 帧一定走了 FU-A（1080p 的 I 帧远大于一个包），所以分片和重组都被测到了。

N1、N2（手写 RTSP 服务端和客户端）按"RTSP 会用就行"的约定跳过，FU-A 的手写放在那里，没做。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N12 M2 板上回环 | 摄像头 296 帧 High 1080p，解码 0 报错 | N12 `1_实现记录.md` 第 10 行 |
| N12 M3 丢 5% | 缺 220 个包，NACK 后全补回，解码 0 报错 | 同上 第 11 行 |
| 手写 FU-A | **没写** | — |

## 依据

- [N12 h264_track_sender.h](../../../../N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/webrtc/h264_track_sender.h) 第 2 行
- [N12 sdp_text.cpp](../../../../N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/webrtc/sdp_text.cpp) 第 203 行
- [N12 1_实现记录.md](../../../../N12_work/n12_webrtc/claude_reference/1_实现记录.md) 第 7～11 行

## 容易答错的地方

- 分片后每一片都带原 NAL 头。不对：原 NAL 头只拆进 FU indicator / FU header，重组时还原。
- 把 S、E 位搞反，或者重组时忘了还原 NAL 头。
- 缺了一片还把剩下的拼起来送解码器。
