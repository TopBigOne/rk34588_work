# 题 03：SPS、PPS、VPS 是什么？没有它们会怎样？你碰到过参数集的问题吗？

> 线：1 编解码 ｜ 出自：Day 1（`doc/sps_pps.md`、`doc/h265_vps.md`）、N0 M3、N5 M2 第一次上板 ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

它们是**参数集**，存的是"怎么解这路码流"的全局信息，不是画面本身：

- **SPS**（序列参数集）：分辨率、profile、level、参考帧个数等。
- **PPS**（图像参数集）：熵编码方式（CAVLC / CABAC）、初始 QP 等。
- **VPS**（视频参数集）：H.265 才有，描述多层、时域分层等更上一层的信息。

没有它们，解码器不知道分辨率和编码工具，**一帧也解不出来**。

**我碰到的问题**（N5 第一次上板）：
- **现象**：有两路推流，MPP 一帧都解不出来。
- **根因**：这两路是 Mac 上 videotoolbox 编的流，封进 MKV 再推 RTSP 以后，**SPS/PPS 只在 SDP 里**（`sprop-parameter-sets`），帧里没有。MPP 只吃码流，看不到 SDP。
- **修复**：解码段在每次（重新）开始后的第一个关键帧前面，补上从流信息里拿到的 VPS/SPS/PPS。真实的 IPC 也有只在 SDP 里给参数集的，所以这个处理要一直留着。

</details>

## 追问三层

<details>
<summary>第 1 层：参数集一般放在哪里？Annex-B 和 avcC 有什么区别？</summary>

有三个地方：

1. **码流里**：Annex-B 格式，每个 NAL 前面是起始码 `00 00 00 01`，SPS/PPS 作为普通的 NAL 放在 IDR 前面。裸 `.h264` 文件、RTSP 收到的流都是这种。
2. **SDP 里**：RTSP 的 `sprop-parameter-sets`，Base64 编码。
3. **容器头里**：MP4 的 `avcC`/`hvcC` box（extradata）。MP4 里的 NAL 前面是**长度**，不是起始码。

N3 实测：写 MP4 后读回来，`extradata[0] = 1`，说明封装器已经把 Annex-B 转成了 avcC（avcC 的第一个字节是版本号 1）。

</details>

<details>
<summary>第 2 层：编码器那边，你是怎么保证每个 IDR 前都有 SPS/PPS 的？</summary>

MPP 编码器设 `MPP_ENC_HEADER_MODE_EACH_IDR`：**每个 IDR 前面都带一份码流头**。这样播放器、录像分段从任何一个 IDR 开始都能解。

另外开头还可以用 `MPP_ENC_GET_HDR_SYNC` 单独取一次头，写在文件最前面（N0 的 `mpp_encoder.cpp`）。

</details>

<details>
<summary>第 3 层：补参数集时，如果帧里本来就有 SPS，会不会重复出问题？</summary>

不会。重复的参数集 MPP 照样接受（N5 `stream_decode_stage.cpp` 第 96 行的注释）。所以简单起见，每次重新开始的第一个关键帧都补，不用先判断帧里有没有。

但要注意：如果补的是**旧的**参数集（比如对端换了分辨率，而我手里还是上次连接的 SDP），就会解错。所以参数集要跟着每次连接更新（N5 里叫 `newStreamInfoPtr`，每次重连带一份新的）。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| 问题 | 两路一帧都解不出来 | N5 `1_实现记录.md` 第 43 行 |
| 修复后板上 4 分钟 | 4 路收到 = 解出 | 同上 第 46 行 |
| MP4 extradata | `extradata[0] = 1`（avcC） | N3 `1_实现记录.md` 第 8 行 |

## 依据

- [Day 1 sps_pps.md](../../../../../1_base_work/day1_yuv2h264/doc/sps_pps.md)、[h265_vps.md](../../../../../1_base_work/day1_yuv2h264/doc/h265_vps.md)
- [N5 1_实现记录.md](../../../../N5_work/n5_mini_nvr/claude_reference/1_实现记录.md) 第 43 行
- N5 `src/pipeline/stream_decode_stage.cpp` 第 83～101 行
- N0 `src/encoder/mpp_encoder.cpp` 第 66～68 行：`MPP_ENC_HEADER_MODE_EACH_IDR`

## 容易答错的地方

- 说"SPS 里存的是第一帧"。参数集不是画面。
- 把 Annex-B 的起始码当成 NAL 的一部分。起始码只是分隔符。
- 只知道放在码流里，不知道 SDP 和 MP4 头也会放。
