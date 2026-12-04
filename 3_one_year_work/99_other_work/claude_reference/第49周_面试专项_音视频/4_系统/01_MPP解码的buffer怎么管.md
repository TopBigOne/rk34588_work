# 题 01：MPP 解码出来的帧放在哪块内存里？这些内存是谁申请、谁释放的？

> 线：4 系统 ｜ 出自：Day 2、Day 6、N5 ｜ 难度：★★

## 先自己答

（不看下面，先在这里写，或者用"语音备忘录"录 1～2 分钟）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

解码出来的帧放在一个 **MppBufferGroup**（内存池）里。我用的是 MPP 文档里的"半内部分配模式"，流程是：

1. 解码器解出第一帧之前，先上报一次 **info change**，告诉我宽、高、stride 和每帧要多大（`buf_size`）。
2. 我按 `buf_size` 建一个内存池，用 `mpp_buffer_group_limit_config` 限制它最多 24 块，再用 `MPP_DEC_SET_EXT_BUF_GROUP` 交给解码器。
3. 最后发 `MPP_DEC_SET_INFO_CHANGE_READY`，解码器开始往池子里的块写帧。

我取到一帧后，这一帧占着池子里的一块。用完调用 `mpp_frame_deinit`，这块就回到池子。我把它包成 `unique_ptr` 加删除器（`MppFramePtr`），作用域一结束就自动归还。

</details>

## 追问三层

<details>
<summary>第 1 层：为什么要限制成 24 块？不限制会怎样？</summary>

- 限制是为了**控制内存**：1080p 的 H.265 一帧约 4.3 MB（实测 `buf_size 4478976`），4 路每路 24 块，**上限**是 400 MB 左右，必须心里有数。（池子是用到时才一块块申请，不是一开始就占满：**推断**，没实测。另外这些是 DRM 内存，不一定算进进程的 RSS 里，所以 N5 实测 RSS 约 190 MB 不矛盾：也是**推断**。）
- 限制还会带来**背压**：池子用完了，解码器拿不到空块，就停下来等。下游用得慢，上游自然变慢，内存不会无限涨。
- 代价是：**下游如果一直攥着帧不还，解码器就会饿死**（见题 09）。所以每个队列的容量都要比 24 小很多，比如 N5 的预览队列只有 3 帧。

</details>

<details>
<summary>第 2 层：三种分配模式有什么区别？你为什么选半内部？</summary>

MPP 开发参考第 3.3 节（`Rockchip_Developer_Guide_MPP_CN.md` 第 460、482、498 行）列了三种：

| 模式 | 谁申请 | 特点 |
|---|---|---|
| 纯内部 | 解码器自己申请 | 最省事；但内存不受用户控制，解码器销毁时帧还没还就可能泄漏或崩溃；零拷贝显示难 |
| 半内部 | 用户建 group 交给解码器，块由 group 申请 | `mpi_dec_test` 默认用这种；能用 `limit_config` 限量 |
| 纯外部 | 用户自己申请好每块（比如显示系统的 buffer），导入 group | 能直接和显示、Android gralloc 共用内存 |

选半内部，是因为能限量、能拿到 dma-buf fd 给 RGA 和 NPU 用，而且不用自己管每一块。

</details>

<details>
<summary>第 3 层：码流中途分辨率变了怎么办？</summary>

解码器会**再报一次 info change**。我的处理（N5 `mpp_decoder.cpp` 第 103～113 行）：

1. 已经有池子，就先 `mpp_buffer_group_clear`，清掉按旧尺寸申请的块。
2. 按新的 `buf_size` 重新 `limit_config`。
3. 再 `SET_EXT_BUF_GROUP` 和 `INFO_CHANGE_READY`。

要注意：clear 之前，下游还攥着的旧帧要先还回来。这一点我没有专门实测过（**推断**），面试时要说清楚。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| H.265 1080p 的 info change | stride 2304×1080，`buf_size 4478976` | Day 6 `m1流程.md` 第 172 行 |
| 每路内存池上限 | 24 块（`kFrameBufferCount`） | N5 `src/decoder/mpp_decoder.h` 第 92 行 |

## 依据

- MPP 开发参考 3.3 节：`rk_code/external/mpp/doc/Rockchip_Developer_Guide_MPP_CN.md` 第 460～500 行
- [N5 mpp_decoder.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/decoder/mpp_decoder.cpp) 第 95～114 行
- [N5 mpp_utils.h](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/common/mpp_utils.h) 第 60～70 行：`MppFrameDeleter`

## 容易答错的地方

- 说成"解码器每帧 malloc 一块"。错：是从池子里拿，用完还回池子，不是每帧申请、释放。
- 忘了说 info change。面试官很爱问"第一帧之前解码器给你的是什么"。
- 把"半内部"说成"外部"：group 是你建的，但块是 group 里申请的，不是你一块一块导入的。
