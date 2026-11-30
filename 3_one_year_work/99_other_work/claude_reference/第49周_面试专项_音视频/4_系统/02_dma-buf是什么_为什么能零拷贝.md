# 题 02：dma-buf 是什么？为什么它能让 MPP、RGA、NPU 之间不拷贝数据？

> 线：4 系统 ｜ 出自：Day 3（EXPBUF）、Day 4、Day 6、N5 ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

dma-buf 是 Linux 内核里**共享一块物理内存的机制**。用户态拿到的是一个**文件描述符（fd）**，这个 fd 就代表那块内存。

硬件模块之间传数据时，传的是这个 fd，而不是把像素拷一份：

- MPP 解码出的帧，用 `mpp_buffer_get_fd` 拿到 fd；
- RGA 用 `importbuffer_fd` 把这个 fd 导入成句柄，直接读写同一块内存；
- NPU 用 `rknn_create_mem_from_fd` 把 fd 绑成模型输入。

三个硬件读写的都是同一块物理内存，CPU 全程不碰像素，所以叫"零拷贝"。

</details>

## 追问三层

<details>
<summary>第 1 层：fd 不就是一个整数吗？为什么能跨模块用？</summary>

- fd 本身只是当前进程的一个编号，它背后指向内核里的一个 dma-buf 对象，对象里记着这块内存的物理页。
- 别的驱动（RGA、NPU）拿到 fd 后，通过内核找到这块内存，再把它映射进自己的 IOMMU 地址空间，就能用 DMA 直接访问。
- 所以"跨模块"是**同一进程里把 fd 交给不同的驱动**。跨进程也可以传（用 unix socket 传 fd），但我的项目里没用过。

（内核里 attach、map 的实现在够用线以外，面试时说到"驱动通过 fd 找到物理页、映射到自己的 IOMMU"就够了。）

</details>

<details>
<summary>第 2 层：零拷贝了，CPU 还要不要管这块内存？</summary>

要管两件事：

1. **CPU 也要读写时的缓存一致性**。比如 Day 6 用 CPU 把大图涂黑（Y=16、UV=128），写之前和写之后要调用 `sync_begin` / `sync_end`。否则 CPU 写的内容可能还在 cache 里没刷进内存，RGA 读到的是旧数据。
2. **生命周期**。fd 和底下的 buffer 要等所有硬件都用完才能释放。我的做法是：帧用 `MppFramePtr` 管理，谁持有这一帧，buffer 就不会被回收。

</details>

<details>
<summary>第 3 层：每帧都 importbuffer_fd 有没有开销？</summary>

有。N5 M3 用 perf 看到，拼图线程在内核的 `rk_iommu_map/zap` 上花了约 11%。**推断**原因是 RGA 每帧都要导入、释放 dma-buf，每次都要建、拆一次 IOMMU 映射。

优化思路：对同一块 buffer 缓存 RGA 句柄，不每帧重新导入。解码器池子里的 buffer 是循环使用的（每路最多 24 块），所以可以按 fd 缓存。这一项在 M3 列为候选，**还没做**。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| 拼图线程 IOMMU 映射开销 | 内核 `rk_iommu_map/zap` 约 11% | N5 `1_实现记录.md` 第 59 行 |
| 零拷贝后的 CPU 下降 | 87.6% → 72.9% | 见题 03 |

## 依据

- [N5 rga_compositor.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/rga/rga_compositor.cpp) 第 19～21 行：`mpp_buffer_get_fd` → `importbuffer_fd`
- [N5 rknn_model.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/npu/rknn_model.cpp) 第 228 行：`rknn_create_mem_from_fd`
- Day 3：V4L2 的 `VIDIOC_EXPBUF` 也是把摄像头 buffer 导出成 dma-buf fd

## 容易答错的地方

- 说"dma-buf 分配了一块共享内存"。不准确：它是**共享已有内存的机制**，内存由某个导出者（MPP、V4L2、DRM）申请。
- 说"零拷贝 = CPU 完全不参与"。CPU 还要做调度和同步；只是不搬像素。
- 把 mmap 和 dma-buf 混为一谈：mmap 是把 buffer 映射到 CPU 能访问的地址，dma-buf 是让各个硬件共享 buffer，两件事可以同时用。
