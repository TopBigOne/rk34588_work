# 题 04：stride 和宽度有什么区别？为什么你的 H.265 1080p 解出来 stride 是 2304？

> 线：4 系统 ｜ 出自：Day 4（NV12 内存排布）、Day 6 M1/M2 ｜ 难度：★★ ｜ 也可以当"遇到过什么问题"来讲

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

- **宽度**是一行里**有效像素**的个数，比如 1920。
- **stride**（hor_stride）是内存里**一行实际占多少字节**，后面可能补了一些不显示的空位。
- 高度方向也一样：ver_stride 是内存里一共几行。

硬件为了访问效率会做对齐，所以 stride 往往比宽度大。我在 Day 6 实测：

| 路 | 编码 | 宽×高 | stride |
|---|---|---|---|
| ch0 | H.264 | 1920×1080 | 1920×**1088** |
| ch3 | H.265 | 1920×1080 | **2304**×1080 |

H.265 的 2304 来自 MPP 的规则：宽先对齐到 256 的倍数，再取**奇数倍**。1920 先对齐成 2048（256×8，偶数倍），`| 256` 变成 2304（256×9）。

所以后面 RGA 处理每一帧时，**必须用这一帧自己的 stride**，不能用宽度，也不能假设每路都一样。

</details>

## 追问三层

<details>
<summary>第 1 层：如果 stride 填错了，画面会是什么样？</summary>

- 把 stride 当成 1920，但实际是 2304：每一行的起点都会往前错 384 字节，越往下错得越多，画面会**斜着撕开**。
- UV 平面的起点也算错：NV12 的 UV 紧跟在 Y 后面，起点 = `horStride × verStride`。算错的话，**颜色整片错位**，常见的是一片绿或者紫。

Day 6 M2 抓了第 30、300 张大图，转成 PNG 检查过：ch3 画面不斜、颜色不错，说明 RGA 用对了 stride。

</details>

<details>
<summary>第 2 层：为什么 H.264 是 1088，H.265 是 2304？规则在哪？</summary>

都是读 MPP 源码确认的（RK3588 的解码硬件走 vdpu34x 这一套 HAL）：

- **H.264**：高对齐到 16（宏块是 16×16），1080 → 1088。宽只有大于 1920 或高大于 1088 时，才用"256 的奇数倍"（`hal_h264d_vdpu34x.c` 第 1209 行）。
- **H.265**：初始化时宽就用 `MPP_ALIGN(宽, 256) | 256`（`hal_h265d_com.c` 第 88 行，在 `hal_h265d_vdpu34x.c` 第 102 行设置）；高只对齐到 8，1080 不变。

为什么要"奇数倍"：常见的说法是避免每一行的起点总落在 DDR 的同一个 bank 上，减少访问冲突。这是**推断**，源码里没有注释说明。

</details>

<details>
<summary>第 3 层：拿到解码帧后，要传给只认"紧凑排列"的下游（比如存成 .yuv 文件），怎么办？</summary>

两种做法：

1. **CPU 逐行拷**：每行只拷前 `width` 个字节，跳过后面补的空位。Y 平面拷 `height` 行，UV 平面拷 `height / 2` 行。
2. **让 RGA 拷**：源用带 stride 的描述，目标用紧凑的描述（stride = 宽度），RGA 一次就搬好。

Day 6 写 NV12 文件用的是第 1 种（`n0_nvr_mosaic/claude_reference/第01周_N0_M1到M3上板/src/sink/nv12_file_writer.cpp` 第 41～57 行：先 `mpp_buffer_sync_begin`，Y 平面逐行拷、UV 平面从 `horStride × verStride` 处开始逐行拷，最后 `sync_end`）。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| H.265 1080p | stride 2304×1080，`buf_size 4478976` | Day 6 `m1流程.md` 第 172 行 |
| H.264 1080p | stride 1920×1088 | Day 6 `m1流程.md` 第 209 行附近 |
| H.265 720p | stride 1280×720（1280 = 256×5，本来就是奇数倍） | Day 6 `m1流程.md` 第 214 行 |

## 依据

- [Day 6 m1流程.md](../../../../../3_one_year_work/N0_work/n0_nvr_mosaic/doc/m1流程.md) 第 212～217 行
- [Day 6 m2流程.md](../../../../../3_one_year_work/N0_work/n0_nvr_mosaic/doc/m2流程.md) 第 89、104 行
- [Day 4 NV12 内存排布](../../../../../1_base_work/day4_rga/doc/0_base_NV12内存排布.md)
- [N5 rga_compositor.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/rga/rga_compositor.cpp) 第 29～33 行：`wrapbuffer_handle` 最后两个参数就是 horStride、verStride

## 容易答错的地方

- 说"stride 是一行的像素数"。对 NV12 的 Y 平面，一个像素一个字节，像素数和字节数正好相等；换成 RGB888，一个像素 3 个字节，就不相等了。说"一行占多少字节"最稳。
- 说"stride 都是 16 对齐"。H.265 在 RK3588 上就不是。
- 只说宽度方向的 stride，忘了 ver_stride（1088 就是 ver_stride）。
