# 题 04：CBR、VBR、AVBR、FIXQP 有什么区别？NVR 该用哪个？

> 线：1 编解码 ｜ 出自：Day 1、N0 M3、N6（**N6 码控实验还没上板**） ｜ 难度：★★

## 先自己答

（不看下面，先写或者录音）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

按 MPP 开发参考里 `rc:mode` 的说法（第 612 行）：

| 模式 | 谁说了算 | 特点 |
|---|---|---|
| **CBR** 固定码率 | 目标码率 | 码率很平，适合带宽固定的传输；画面复杂时画质会掉 |
| **VBR** 可变码率 | 最大、最小码率 | 复杂画面多给码率，简单画面少给 |
| **AVBR** 自适应码率 | 静止时最小码率起作用，运动时最大码率起作用 | 平均码率接近目标；监控场景大部分时间是静止的，能省很多存储 |
| **FIXQP** 固定 QP | QP 固定 | 码率完全不控，只用来调试和评估 |

**NVR 录像**：画面大部分时间不动，用 **AVBR 或 VBR** 更省存储。**实时传输**带宽紧张时用 **CBR**，码率最稳。

我在 N0 M3 用的是 CBR：H.265、目标 4 Mbps、30 fps、GOP 60。实测 1803 帧（60.1 秒）编出 29806407 字节，算下来**约 3.97 Mbps**，和目标很接近。

</details>

## 追问三层

<details>
<summary>第 1 层：CBR 下 bps_max、bps_min 你是怎么设的？</summary>

N0 `mpp_encoder.cpp` 第 52～55 行：

- `bps_target` = 目标码率
- `bps_max` = 目标 × 17/16
- `bps_min`：CBR 时是目标 × 15/16，其他模式是目标 / 16

这套比例和 MPP 自带的 `mpi_enc_test` 一样（`test/mpi_enc_test.c` 第 344～363 行，已核对）。源码注释写的是 "CBR mode has narrow bound" / "VBR mode has wide bound"，意思是：CBR 只允许在目标上下约 6% 浮动；VBR/AVBR 的下限放到目标的 1/16，静止画面可以压得很省。FIXQP 不设码率。

</details>

<details>
<summary>第 2 层：码率限制住了，画质靠什么调？QP 和码率是什么关系？</summary>

- 码控本质上是**每一帧选一个 QP**。QP 越大，量化越粗，码率越低，画质越差；QP 越小则相反。
- 码控模式决定"怎么选 QP 才能满足码率要求"。
- 还可以用 `qp_min`、`qp_max` 给画质设上下限：比如 `qp_max` 设低一点，复杂画面码率会超，但不会糊得太厉害。

见题 05。

</details>

<details>
<summary>第 3 层：同样是 4 Mbps，CBR 和 AVBR 在监控画面上差多少？</summary>

**还没实测**。这正是 N6 的码控实验要回答的（同一段片源，CBR / VBR / AVBR / FIXQP 各编一遍，比较码率曲线、文件大小、PSNR）。N6 的参考代码写完了，但还没上板（截至 2026-11-30）。

面试前要是还没跑，就说："我设计了这个实验，脚本写好了，预期 AVBR 在静止画面能省很多，但数字还没测。"**不要编数字**。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N0 M3 H.265 CBR 4 Mbps | 1803 帧、29806407 字节、约 3.97 Mbps | 项目记忆 `project_n0_status.md`（2026-11-26 上板） |
| 编码参数 | CBR、4 Mbps、30 fps、GOP 60 | N0 `app/app_config.h` 第 43～45 行 |
| 各模式对比 | **未实测**（N6 待上板） | — |

码率算法：29806407 字节 × 8 ÷ (1803 ÷ 30 秒) ≈ 3.97 Mbps。

## 依据

- MPP 开发参考第 612～615 行（`rc:mode`、`bps_max`、`bps_min`），第 963、974 行（`mpi_enc_test` 的 `-rc` 参数）
- N0 `claude_reference/第01周_N0_M1到M3上板/src/encoder/mpp_encoder.cpp` 第 44～56 行
- [N6 0_计划.md](../../../../N6_work/n6_rate_control/claude_reference/0_计划.md)

## 容易答错的地方

- 说"CBR 每一帧大小都一样"。不是：I 帧还是比 P 帧大很多，CBR 只保证一段时间内的**平均**码率稳定。
- 把 `mpi_enc_test` 的 `-rc` 数字记错：0 是 VBR，1 是 CBR，2 是 FIXQP，3 是 AVBR（MPP 文档第 963 行）。
