# 题 09：用 MPP 做一次 H.265 编码，要调哪些接口？顺序是什么？

> 线：1 编解码 ｜ 出自：Day 1、Day 3、N0 M3 ｜ 难度：★★ ｜ 面试官可能让你**在白板上写出主要步骤**

## 先自己答

（不看下面，先在纸上写出步骤）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

五步：

1. **创建**：`mpp_create` 拿到 `MppCtx` 和 `MppApi`；`MPP_SET_OUTPUT_TIMEOUT` 设成阻塞（**要在 `mpp_init` 之前设**）；`mpp_init(ctx, MPP_CTX_ENC, MPP_VIDEO_CodingHEVC)`。
2. **配置**：`mpp_enc_cfg_init` 拿到配置对象，设三组参数：
   - `prep:*`：输入图像的宽、高、hor_stride、ver_stride、格式（NV12）；
   - `rc:*`：码控模式、码率、帧率、GOP；
   - `codec:*`：编码类型，H.264 还要设 profile、CABAC。
   然后 `MPP_ENC_SET_CFG` 写回去；再设 `MPP_ENC_SET_HEADER_MODE` = `EACH_IDR`，每个 IDR 前都带 SPS/PPS。
3. **送帧**：把 NV12 数据放进 `MppBuffer`，包成 `MppFrame`，`encode_put_frame`。
4. **取包**：`encode_get_packet` 拿到 `MppPacket`，写文件或者推流，用完释放。
5. **结束**：送一个**带 EOS 标志、不带画面**的帧，把编码器里剩下的包都取完，再 `mpp_destroy`。

</details>

## 追问三层

<details>
<summary>第 1 层：prep 里的 stride 填错了会怎样？</summary>

编码器按 stride 去读每一行。stride 填得和 buffer 的实际排布不一样，读进去的图就是**斜的、颜色错位**的，编出来的码流照样能播，但画面是坏的。

N0 M3 的做法：编码器的 stride **直接从拼好的大图上取**（1920×1088），保证和实际排布一致（`m3_encode_mosaic.cpp` 第 62～68 行）。

</details>

<details>
<summary>第 2 层：编码输入的帧能不能零拷贝？</summary>

能。只要输入的画面本来就在 `MppBuffer`（或者能导入成 MppBuffer 的 dma-buf）里，直接 `mpp_frame_set_buffer` 就行，不用拷贝。

- Day 3：摄像头 V4L2 的 buffer 用 `VIDIOC_EXPBUF` 导出成 dma-buf fd，再导入成 MppBuffer，直接送编码器（M3 零拷贝导入）。
- N0 M3：RGA 拼好的大图本身就在 MppBuffer 里，直接送编码器。

</details>

<details>
<summary>第 3 层：编码器多快？瓶颈在哪？</summary>

N0 M3 板上实测（4 路解码 → RGA 拼图 → H.265 编码，1080p）：1803 帧用 15874 ms，**113.6 fps**；跑两次输出的 md5 一样（884ce0a8…）。

这是整条流水线的速度，不是单独编码器的速度，因为 4 路解码和 RGA 都在里面。要单独测编码器，就得只喂编码器（比如反复送同一帧）。**没单独测过**。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N0 M3 流水线 | 1803 帧、15874 ms、113.6 fps；两次 md5 一致 | 项目记忆 `project_n0_status.md`（2026-11-26） |
| 输出 | 29806407 字节；ffprobe hevc 1920×1080 1803 帧，ffmpeg 解码 0 报错 | 同上 |

## 依据

- N0 `claude_reference/第01周_N0_M1到M3上板/src/encoder/mpp_encoder.cpp` 第 25～68 行（创建、配置），第 113～127 行（送帧、取包、EOS）
- MPP 开发参考 3.4～3.6 节（第 533 行起）
- [Day 1 mpi_enc_test.cpp 中 mpp 函数分类速查](../../../../../1_base_work/day1_yuv2h264/mpi_enc_test.cpp中mpp函数分类速查.md)

## 容易答错的地方

- 忘了设 HEADER_MODE，录像分段、中途打开的播放器就找不到 SPS/PPS。
- EOS 送完就直接 destroy，最后几帧的包丢了。
- `MPP_SET_OUTPUT_TIMEOUT` 放在 `mpp_init` 后面设，不生效。
