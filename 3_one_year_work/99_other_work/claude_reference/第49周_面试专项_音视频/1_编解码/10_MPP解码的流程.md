# 题 10：用 MPP 解码一路 H.264/H.265，要调哪些接口？送码流时要注意什么？

> 线：1 编解码 ｜ 出自：Day 2、Day 6、N5 ｜ 难度：★★

## 先自己答

（不看下面，先在纸上写出步骤）

---

## 30 秒版答案

<details>
<summary>答完再展开</summary>

1. **创建**：`mpp_create` → `mpp_init(ctx, MPP_CTX_DEC, 编码类型)`。
2. **送码流**：把一帧码流包成 `MppPacket`（顺手 `mpp_packet_set_pts` 带上时间戳），`decode_put_packet`。
   - 返回 `MPP_OK`：送进去了；
   - 返回 `MPP_ERR_BUFFER_FULL`：解码器的输入满了，**先去取帧**，再重送这个包。
3. **取帧**：循环 `decode_get_frame`：
   - 取到空：还没解出来，回去送下一个包；
   - 取到 **info change** 帧：按新的宽高、stride、`buf_size` 准备内存池，`SET_EXT_BUF_GROUP`、`INFO_CHANGE_READY`，然后接着取（见系统线题 01）；
   - 取到正常帧：交给下游，用完 `mpp_frame_deinit`。
4. **结束**：送一个带 EOS 的空包，把剩下的帧都取完（排空），再 `mpp_destroy`。

送码流要注意：**一个包最好正好是一帧**。我的 N5 是从 libavformat 拿到的，每个 `AVPacket` 本来就是一帧，直接送。

</details>

## 追问三层

<details>
<summary>第 1 层：如果拿到的是一个裸 .h264 文件，一次读 4KB 送进去行不行？</summary>

行，但要让 MPP **自己分帧**。MPP 开发参考第 3.3 节（第 326～330 行附近）说了两种方式：

- **外部分帧**：调用方先把码流切成一帧一帧再送。效率高，但要自己解析。瑞芯微的 Android SDK 用这种。
- **内部分帧**：随便切块送，MPP 自己找帧边界（`need_split`）。用起来简单，效率会受一点影响。`mpi_dec_test` 读文件用的就是这种。

N5 从 RTSP 拿到的就是整帧，所以不需要内部分帧。

</details>

<details>
<summary>第 2 层：为什么 put_packet 会返回"满了"？这时候该怎么办？</summary>

解码器内部的输入队列有上限，下游取帧慢、或者内存池没 buffer 了，它就不再收新的包。

正确的处理是：**这个包先别丢**，去 `decode_get_frame` 把能取的帧都取走（腾出空间），再重送同一个包。不能因为"满了"就把包扔掉，那样就是丢帧，后面会花屏到下一个 IDR。

N5 就是这样写的（`stream_decode_stage.cpp` 第 158～173 行 `feedFrame`）：循环里先送；**不管送没送进去都取一次帧**；返回 Full 就 `usleep` 一小会儿，再送同一块。

</details>

<details>
<summary>第 3 层：解码出来的帧，时间戳是从哪来的？</summary>

我在送包时用 `mpp_packet_set_pts` 设了时间戳（N5 里是 RTP 时间戳换算成的微秒），**推断** MPP 会把它带到对应的输出帧上，用 `mpp_frame_get_pts` 读回来。

这一点 N5 实现记录里明确写了是"**推断**，N10 也是推断"。检测结果和事件录像都依赖它：如果不成立，事件录像的开始、结束时间会错。上板时要专门核对一次（比如打印输入、输出的 pts 对照）。

</details>

## 我的实测数据

| 数据 | 值 | 出处 |
|---|---|---|
| N0 M1（Day 6 重写）4 路解码 | 1803 / 1803 / 60 / 60 帧，错误帧 0，总用时 2948 ms | 项目记忆 `project_n0_status.md`（2026-11-26） |
| N5 板上 4 分钟 | 4 路收到 = 解出 | N5 `1_实现记录.md` 第 46 行 |
| N4 回放 | MPP 解出的帧和 ffmpeg 软解 md5 一致 | 项目记忆 N4 一节 |

## 依据

- [N5 mpp_decoder.cpp](../../../../N5_work/n5_mini_nvr/claude_reference/第21周_N5_M3_性能分析/src/decoder/mpp_decoder.cpp) 第 42～85 行：`feed`、`getFrame`
- MPP 开发参考 3.1～3.3 节（第 296 行起），第 326～334 行（分帧、输入码流的消耗）
- [Day 2 具体写day2_h2642yuv的流程.md](../../../../../1_base_work/day2_h2642yuv/具体写day2_h2642yuv的流程.md)

## 容易答错的地方

- 第一次 `get_frame` 拿到的是 info change，当成真正的帧去处理，会崩溃或者画面错乱。
- 送完 EOS 不排空就销毁，最后几帧没了。
- put 返回"满了"就把包丢掉。
