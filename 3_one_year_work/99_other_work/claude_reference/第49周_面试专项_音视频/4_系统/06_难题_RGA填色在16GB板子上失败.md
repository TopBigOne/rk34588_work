# 题 06：说一个你遇到过的硬件相关的坑。（RGA 填色失败）

> 线：4 系统 ｜ 出自：Day 6 M2（2026-11-17） ｜ 难度：★★ ｜ "你遇到过什么难题"类，按 **现象 → 定位 → 根因 → 修复** 讲

## 先自己答

（不看下面，按四步讲一遍，录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

- **现象**：做 4 路拼图时，想先用 RGA 的 `imfill` 把大图整张涂黑。板子上调用直接失败。
- **定位**：看内核日志 `dmesg`，报的是 `rga_policy: invalid function policy`，说明 RGA 驱动在给这个请求挑核时没找到能用的核。
- **根因**：查 RGA FAQ 得知，RK3588 上**填色只有 RGA2 核能做**，而 **RGA2 只能访问 4GB 以内的内存**。板子有 16GB 内存，MPP 申请的 buffer 不一定在 4GB 以内，所以没有核能接这个活。缩放、贴图走的是 RGA3，没有这个限制，所以那些都正常。
- **修复**：涂黑改成 CPU 做（Y 写 16，UV 写 128，前后加 `sync_begin/end`），而且只在开头做一次。之后每帧只用 RGA3 贴图。

</details>

## 追问三层

<details>
<summary>第 1 层：为什么涂黑是 Y=16、UV=128，不是全 0？</summary>

- NV12 是 YUV 格式。视频常用的"有限范围"里，黑色的 Y 是 16。
- U、V 表示色差，128 表示"没有颜色偏移"（灰度）。
- 如果全写 0：Y=0 比标准黑还黑，问题不大；但 U=V=0 是**很重的绿色**，画面会一片绿。

</details>

<details>
<summary>第 2 层：除了改成 CPU，还有别的修法吗？</summary>

有几种思路（都**没试过**）：

1. 让需要 RGA2 处理的 buffer 申请在 4GB 以内。RGA FAQ 第 1440～1446 行明确说了：RK3588 上 color fill 只有 RGA2 能做，"必须分配 4G 以内内存空间的内存"，示例代码是 librga 的 `samples/allocator_demo/src/rga_allocator_dma32_demo.cpp`。大图是我们自己申请的，可以单独用 DMA32 堆申请（**没试过**）。
2. 不涂黑：每帧都把 4 个格子贴满，大图就不需要预先清空。但某一路断线时，它的格子要有个"无信号"画面，还是得填。
3. RGA FAQ 第 1.9 问还提到：内存超过 4GB 时，驱动有时会走 swiotlb，用 CPU 把高位内存拷到低位再交给硬件，耗时会变成正常的 3～4 倍。所以**在大内存板子上，RGA2 的活要特别留意**。

我选 CPU，是因为涂黑只在开头做一次，CPU 开销可以忽略，最简单。

</details>

<details>
<summary>第 3 层：从这件事你学到了什么？</summary>

1. **硬件调用失败，先看 `dmesg`**。用户态只返回一个错误码，原因在内核日志里。
2. **同一个模块的不同核能力不一样**。RGA 有的操作成功、有的失败，要想到"是不是被分到了不同的核"。
3. **内存大小会影响硬件行为**。同样的代码，4GB 的板子能跑，16GB 的就不行。这类问题换板子才会暴露，要写进文档。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| 失败时的内核日志 | `rga_policy: invalid function policy` | Day 6 `m2流程.md` 第 109 行 |
| 板子内存 | 16GB | 同上 |

## 依据

- [Day 6 m2流程.md](../../../../../3_one_year_work/N0_work/n0_nvr_mosaic/doc/m2流程.md) 第 118～122 行、第 326～327 行
- RGA FAQ：`rk_code/external/linux-rga/docs/Rockchip_FAQ_RGA_CN.md`（Day 6 记录的是第 1442 行，Q4.5）；第 897～899 行（Q1.9，大内存时 swiotlb 变慢）；第 926 行附近有日志 `RGA2 only support under 4G memory!`

## 容易答错的地方

- 说成"RGA 不支持 16GB 内存"。不准确：**RGA3 支持**，只有 RGA2 受限。
- 只讲修复，不讲怎么定位。面试官最想听的是 `dmesg` 这一步。
