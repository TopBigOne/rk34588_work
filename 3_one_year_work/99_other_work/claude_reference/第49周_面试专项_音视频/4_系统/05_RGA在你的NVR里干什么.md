# 题 05：RGA 是什么？在你的 NVR 里用在哪几个地方？

> 线：4 系统 ｜ 出自：Day 4、Day 6、N0、N5 ｜ 难度：★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

RGA 是 Rockchip 芯片上的 **2D 图像处理硬件**，能做缩放、裁剪、旋转、颜色格式转换、贴图合成。用它代替 CPU 做这些逐像素的活，CPU 就省下来了。

在 mini NVR 里用在三个地方：

1. **拼图**：把 4 路解码帧各自缩小，贴进一张 1920×1080 的大图（2×2 宫格）。
2. **检测前处理**：把第 0 路的解码帧做 letterbox（等比缩放、四周补边），同时把 NV12 转成模型要的 RGB。
3. **显示前的颜色转换**：把拼好的 NV12 大图转成 RGBX，交给 Qt 显示。

三处都是用 dma-buf fd 直接导入 MPP 的 buffer，不拷贝（见题 02）。

</details>

## 追问三层

<details>
<summary>第 1 层：RGA 用起来的基本步骤是什么？</summary>

以 im2d API 为例（N5 `rga_compositor.cpp`）：

1. `importbuffer_fd(fd, 字节数)`：把 dma-buf 导入成 RGA 句柄。
2. `wrapbuffer_handle(句柄, 宽, 高, 格式, horStride, verStride)`：描述这张图长什么样。
3. 调用操作，比如 `imresize`、`improcess`（带源区域、目标区域）。
4. 用完 `releasebuffer_handle`。

注意第 2 步：源图要用**这一帧自己的 stride**（见题 04）。

</details>

<details>
<summary>第 2 层：RK3588 上 RGA 有几个核？有什么区别？</summary>

RK3588 上有 **2 个 RGA3 核、1 个 RGA2 核**（RGA FAQ 第 1440 行）。我真正碰到的区别是：

- **RGA2 只能访问 4GB 以内的内存**，RGA3 没有这个限制。
- 有些功能、格式只有 RGA2 能做：填色（color fill），以及 YUV422/420 **planar**（三平面）格式。我们用的 NV12 是 semi-planar，不受影响。

这两条加在一起，就是我在 Day 6 碰到的那个坑（见题 06）。

</details>

<details>
<summary>第 3 层：RGA 的负载你看过吗？会不会成为瓶颈？</summary>

看过。N5 M3 基线（4 路 + 预览 + 检测）里 **RGA 负载 26%**，还有余量，不是瓶颈。

如果路数加到 8 路、16 路，RGA 每秒要做的缩放次数成倍增加，就要看负载会不会顶满。可以降预览帧率，或者让小格子用解码器的缩小输出，减少 RGA 的工作量（后一种是**推断**，没试过）。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| RGA 负载 | 26%（4 路 + 预览 + 检测） | N5 `1_实现记录.md` 第 58 行 |
| Day 6 拼图 | 1803 张大图，7164 ms，251.7 张/秒 | 项目记忆 `project_day6_status.md` |

## 依据

- [Day 4 文档](../../../../../1_base_work/day4_rga/doc/)：M1～M3 的需求和代码
- [N5 rga_compositor.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/rga/rga_compositor.cpp)、[rga_preprocessor.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/rga/rga_preprocessor.cpp)
- RGA 开发文档：`rk_code/external/linux-rga/docs/Rockchip_Developer_Guide_RGA_CN.md`

## 容易答错的地方

- 说"RGA 是 GPU"。不是：GPU 是 Mali，RGA 是单独的 2D 硬件。
- 只说"缩放"，说不出在自己项目里的三个具体用途。面试官要听的是你用它做了什么。
