# 题 02：RTP 头有哪些字段？一帧视频怎么变成一串 RTP 包？

> 线：3 传输 ｜ 出自：N9 M3（手写 RTP 发送，Mac 实测，**没上板**）、N12 ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RTP 固定头 **12 字节**：

```
 0                   1                   2                   3
|V=2|P|X| CC  |M|     PT      |       sequence number         |
|                         timestamp                            |
|                           SSRC                               |
```

| 字段 | 位数 | 意思 |
|---|---|---|
| V | 2 | 版本，固定是 2（所以第一个字节常常是 `0x80`） |
| P / X / CC | 1 / 1 / 4 | 填充、扩展头、CSRC 个数，一般都是 0 |
| **M** | 1 | marker：视频里表示"这是这一帧的**最后一个包**" |
| **PT** | 7 | 载荷类型，动态类型用 96～127，具体是什么看 SDP 的 `rtpmap` |
| **seq** | 16 | 每发一个包加 1，接收端用它发现**丢包、乱序** |
| **timestamp** | 32 | 采样时刻，视频按 90kHz；**同一帧的所有包时间戳相同** |
| **SSRC** | 32 | 这路流的身份号，区分不同的流 |

**一帧变成一串包**：按 MTU 切。N9 手写的 `RtpPsSender`：每包载荷最多 1400 字节（12 + 1400 + IP/UDP 头 28 = 1440 < 1500，不会被 IP 分片），每包 seq 加 1，时间戳都一样，最后一个包 M=1。

N9 Mac 实测推 3 秒：收到 1928 个 RTP 包、74 帧，PT 96、seq 连续，换帧前一个包 M=1。

</details>

## 追问三层

<details>
<summary>第 1 层：seq 只有 16 位，很快就绕回了，接收端怎么判断谁先谁后？</summary>

30 fps、每帧二十几个包，65536 个包不到一分钟就绕回 0。

做法是**扩展成 64 位**：用"新序号 − 上一个序号"按 **int16** 算差值，差值在 ±32768 以内就认为是离得最近的那个。N12 测试接收端的 `NackRequester` 就是这么写的：

```cpp
const int64_t extendedSequence =
    highestExtendedSequence + static_cast<int16_t>(sequenceNumber -
                                                   static_cast<uint16_t>(highestExtendedSequence));
```

时间戳 32 位绕回也是同一个思路（封装线题 08）。

</details>

<details>
<summary>第 2 层：seq 和 timestamp 的起点为什么是随机的？SSRC 是怎么定的？</summary>

- RFC 3550 建议 seq 和时间戳的起点随机，让已知明文的攻击更难（N9 代码注释引用了 5.1 节）。所以接收端只能看**差值**。
- SSRC 一般随机生成，保证同一个会话里不撞。**GB28181 例外**：平台在 INVITE 的 SDP 里用 `y=` 指定 SSRC，设备必须照着填。N9 实测 SSRC = `y=` 那串数字的十进制值（本线题 09）。

</details>

<details>
<summary>第 3 层：N9 推的是 PS，切包的方式和推裸 H.264 有什么不一样？</summary>

- **PS over RTP**（N9）：PS 已经是一整块字节流，**按 1400 字节直接切**，不管里面的 NAL 边界。接收端按 M 位把一帧的包拼回来，再交给 PS 解复用器。
- **H.264 over RTP**（RFC 6184，N12 用 libdatachannel 打包）：要**按 NAL 打包**：小 NAL 一个包一个，大 NAL 用 FU-A 分片，每片都带分片头（本线题 03）。

这也是 GB28181 用 PS 的一个好处：发送端简单，不用懂 H.264 的 NAL。代价是多了一层 PS 头。

</details>

## 我的实测数据（Mac，N9 还没上板）

| 数据 | 值 | 出处 |
|---|---|---|
| ACK 后推 3 秒 | 1928 个 RTP 包、74 帧；PT 96、SSRC = y=、seq 连续、换帧前 M=1 | N9 `1_实现记录.md` 第 39 行 |
| 每包载荷上限 | 1400 字节 | `rtp_ps_sender.h` 第 10 行 |
| 1803 帧 → PS | 58502558 字节，1939 个 PES | N9 `1_实现记录.md` 第 36 行 |

74 帧发 1928 个包，平均一帧约 26 个包：这是 1080p、约 4 Mbps 的 aaa.264（约 16 KB 一帧）。**这是推算，没逐帧统计。**

## 依据

- [N9 rtp_ps_sender.cpp](../../../../N9_work/n9_gb28181/claude_reference/第37周_N9_M3_PS封装推流/src/rtp/rtp_ps_sender.cpp) 第 44～80 行
- [N9 rtp_ps_sender.h](../../../../N9_work/n9_gb28181/claude_reference/第37周_N9_M3_PS封装推流/src/rtp/rtp_ps_sender.h) 第 9～10 行
- [N12 n12_test_receiver.cpp](../../../../N12_work/n12_webrtc/claude_reference/第32周_N12_M3_延迟对比和弱网/test_receiver/n12_test_receiver.cpp) 第 56～63 行：seq 扩展

## 容易答错的地方

- 说"每个 RTP 包的时间戳都不一样"。同一帧的包时间戳**相同**，靠 seq 排序。
- 把 M 位说成"关键帧标志"。它在视频里是"一帧结束"。
- 载荷切得接近 1500 字节。要给 RTP、UDP、IP 头留空间（还有 SRTP、隧道等），否则会被 IP 分片，丢一片整包都没了。
