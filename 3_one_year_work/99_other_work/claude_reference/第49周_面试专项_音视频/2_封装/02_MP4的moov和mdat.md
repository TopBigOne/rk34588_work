# 题 02：MP4 的 moov 和 mdat 各存什么？moov 放在文件末尾有什么问题？

> 线：2 封装 ｜ 出自：N3 M1、N4（Mac 用 `mp4_box_walker` 核对过） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

MP4 由一个个 **box** 组成，每个 box 开头是"4 字节长度 + 4 字节类型"。最重要的几个：

| box | 存什么 |
|---|---|
| `ftyp` | 文件类型、兼容的标准 |
| `mdat` | **媒体数据本身**：一帧帧的压缩码流，一个挨一个 |
| `moov` | **索引和描述**：有几条轨道、编码参数（`avcC` 里的 SPS/PPS）、每一帧在 mdat 里的偏移和大小、时间戳、哪些是关键帧 |

播放器要先读到 `moov`，才知道每一帧在哪、什么时候播。

**moov 放在末尾的问题**：
1. 录像过程中 `moov` 还没写，**断电或者 kill -9，文件就打不开**，前面录的全没了。
2. 网络播放（边下边播）时，要先下到文件末尾拿到 moov 才能开始播。

普通 MP4 默认就是这样：N3 M1 写出来的顶层 box 顺序是 `ftyp free mdat moov`，moov 在最后，因为写完所有帧才知道索引。

</details>

## 追问三层

<details>
<summary>第 1 层：那录像怎么办？</summary>

用 **fMP4**（分片 MP4），见题 03。简单说，就是把一个大 moov 拆成很多个小的 `moof`，每个片段自带自己的索引，写完一个片段这个片段就能播了。

网络点播的普通 MP4 则可以用 `-movflags faststart`：写完后把 moov 挪到文件开头（要重写整个文件，不适合正在录的文件）。

</details>

<details>
<summary>第 2 层：moov 里"每一帧在哪"是怎么记的？</summary>

在 `moov/trak/mdia/minf/stbl` 下面有几张表（够用线以内知道名字和作用就行）：

| box | 作用 |
|---|---|
| `stsz` | 每个 sample（帧）的大小 |
| `stco` / `co64` | 每个 chunk 在文件里的偏移 |
| `stsc` | 每个 chunk 里有几个 sample |
| `stts` | 每个 sample 的时长（推出 DTS） |
| `ctts` | PTS 和 DTS 的差（有 B 帧才需要） |
| `stss` | 哪些 sample 是关键帧（seek 用） |

播放器 seek 时，查 `stss` 找最近的关键帧，再用其他表算出它在文件里的位置。

</details>

<details>
<summary>第 3 层：你怎么看一个 MP4 的结构？</summary>

N3 写了一个小工具 `tools/mp4_box_walker.cpp`：从文件开头读"长度 + 类型"，跳过 box 内容读下一个，把顶层 box 列出来，还能往下钻 `avcC` 看字段。用它核对过：

- 普通 MP4：`ftyp free mdat moov`；
- fMP4 正常关闭：`ftyp moov (moof mdat)×N mfra`；
- fMP4 被 kill -9：没有 `mfra`。

也可以用现成的工具（`MP4Box -info`、`mp4dump`、网页版 MP4 分析器），但自己写一遍，box 的结构就记住了。

</details>

## 我的实测数据（都是 Mac 上测的，N3 还没上板）

| 数据 | 值 | 出处 |
|---|---|---|
| 普通 MP4 顶层 box | `ftyp free mdat moov` | N3 `1_实现记录.md` 第 9 行 |
| fMP4 正常 / kill -9 | `ftyp moov (moof mdat)×N mfra` / 没有 `mfra` | 同上 第 86 行 |
| `avcC` | configurationVersion = 1 | 同上 第 11 行 |

## 依据

- [N3 1_实现记录.md](../../../../N3_work/n3_recorder/claude_reference/1_实现记录.md)
- N3 `claude_reference/第14周_N3_M4_循环覆盖和断电保护/tools/mp4_box_walker.cpp`（各周快照里都有）

## 容易答错的地方

- 说"moov 存视频数据"。反了：数据在 mdat，moov 是索引。
- 说"MP4 不能边录边播"。普通 MP4 不行，fMP4 可以。
