# 题 04：Annex-B 和 AVCC 有什么区别？什么时候要互相转换？

> 线：2 封装 ｜ 出自：N3 M1（Mac 核对）、N5、N9 ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

两种都是把一个个 NAL 单元**排在一起**的方式，区别在**怎么分隔**和**参数集放在哪**：

| | Annex-B | AVCC（MP4 用的） |
|---|---|---|
| 分隔方式 | 起始码 `00 00 00 01` 或 `00 00 01` | 每个 NAL 前面放它的**长度**（一般 4 字节，大端） |
| SPS/PPS 放哪 | 作为普通 NAL 混在码流里（一般在 IDR 前） | 放在容器头的 `avcC` box（extradata）里 |
| 谁用 | 裸 `.h264` 文件、RTSP 收到的流、TS、PS、MPP | MP4、FLV、MKV |

**什么时候要转**：
- 写 MP4 / FLV：Annex-B → AVCC。
- 从 MP4 读出来送给 MPP 解码：AVCC → Annex-B，而且要把 `avcC` 里的 SPS/PPS 补到关键帧前面。

N3 在 Mac 上核对过：写出的 MP4 里，`mdat` 第一帧开头是 `00 00 00 33`（长度 0x33 = 51 字节），不是起始码；`avcC` 的 configurationVersion = 1。说明是 libavformat 的 mp4 封装器自动转的。

</details>

## 追问三层

<details>
<summary>第 1 层：为什么 Annex-B 里会出现"防竞争字节" 00 00 03？</summary>

起始码是 `00 00 01`。如果 NAL 内容里刚好也出现 `00 00 01`，解析器就会误以为是新的 NAL 开始了。

所以编码器在 NAL 内容里只要遇到连续两个 `00` 后面跟着 `00`～`03`，就**插一个 `03`**（emulation prevention byte）。解析 SPS 这类内容时，要先把这些 `03` 去掉，才能按位读字段。

AVCC 用长度分隔，本来不会误判，但 NAL 内容是同一份，所以里面照样有 `03`。

</details>

<details>
<summary>第 2 层：avcC 里除了 SPS/PPS 还有什么？</summary>

主要有：

- configurationVersion（= 1）
- profile、兼容性标志、level（就是 SPS 里的那几个字节）
- **lengthSizeMinusOne**：长度字段占几个字节减 1，一般是 3，也就是 4 字节长度
- SPS 的个数和内容、PPS 的个数和内容

H.265 对应的是 `hvcC`，还多了 VPS。

</details>

<details>
<summary>第 3 层：在你的项目里，哪些地方处理过这种转换？</summary>

| 地方 | 做了什么 |
|---|---|
| N3 录像 | Annex-B 交给 libavformat，它转成 AVCC 写 MP4（自己没写转换） |
| N3 | 从 extradata 里挑出 VPS/SPS/PPS（`common/annexb_utils`） |
| N4 回放 | 从 MP4 读出的包转回 Annex-B 送给 MPP（`VideoPacket` 是 Annex-B 包） |
| N5 | 关键帧前补 SDP 里的参数集（见编解码线题 03） |
| N9 PS 封装 | 关键帧缺 SPS/PPS 时补上（`annexb_frame_builder`） |

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| MP4 `mdat` 第一帧开头 | `00 00 00 33`（4 字节长度） | N3 `1_实现记录.md` 第 11 行（Mac） |
| `avcC` | configurationVersion = 1；`extradata[0] = 1` | 同上 第 8、11 行 |

## 依据

- [N3 1_实现记录.md](../../../../N3_work/n3_recorder/claude_reference/1_实现记录.md) 第 8～11 行、第 16 行
- [N4 1_实现记录.md](../../../../N4_work/n4_playback/claude_reference/1_实现记录.md) 第 25 行
- [N9 1_实现记录.md](../../../../N9_work/n9_gb28181/claude_reference/1_实现记录.md) 第 44 行

## 容易答错的地方

- 说"起始码是 NAL 的一部分"。它只是分隔符。
- 说"MP4 里也有起始码"。没有，是长度。
- 从 MP4 读出来直接送 MPP，忘了补参数集，第一帧就解不出来。
