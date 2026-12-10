---
name: mpp-raii-lifecycle
description: Use when writing, reviewing or debugging C++ code that owns Rockchip MPP (rk_mpi) objects — MppCtx, MppBufferGroup, MppFrame, MppPacket, external dma-buf buffers committed to a group — or wraps them in unique_ptr / RAII deleters; when a decoder is destroyed or swapped mid-stream (seek, config switch, channel restart); or when memory, dma-buf count or fd count grows over time, syslog shows "deinit with ... bytes not released", "clear_slots_impl" assertion, or an orphan buffer group. 中文关键词：MPP 内存泄漏、销毁解码器、切换配置、析构顺序、智能指针删除器。
---

# MPP 对象的生命周期和 C++ RAII

## 核心原则

MPP 是 C 库，对象之间有**引用关系**：帧拿着 buffer，帧槽（slot）拿着参考帧的 buffer，组拿着 buffer，外部 buffer 的 fd 归我们。
RAII（`unique_ptr` + 删除器）只保证"每个句柄各自被释放一次"，**不保证它们之间的先后顺序，也不会替你调 `reset`**。
所以：单个句柄用 RAII 包；跨对象的释放顺序在析构函数里**显式写出来**。

## 什么时候用

- 写 / 改 / review 任何持有 `MppCtx`、`MppBufferGroup`、`MppFrame`、`MppPacket` 的 C++ 类
- 解码器要在**码流中途**销毁：seek 重建、换内存配置、多路里关掉一路、出错重启
- 外部分配 buffer（dma-heap、DRM dumb）commit 进 MPP 组
- 现象：来回切换 / 反复重建后 dma-buf 个数、进程 fd 个数、`MPP 内部组总量` 慢慢涨，进程退出才回来

不适用：只解到 EOS 就退出的一次性程序（EOS 时 DPB 已清空，不 reset 也不漏）——但加上 reset 也没坏处。

## 必须遵守的销毁顺序

```
停掉所有用解码器的线程（join）
→ 所有 MppFramePtr / MppPacketPtr 已经析构（帧手里拿着 buffer 引用）
→ decoderApi->reset(ctx)        ← 中途销毁必须有
→ mpp_destroy(ctx)
→ mpp_buffer_group_put(组)       （MppBufferGroupPtr.reset()）
→ close 我们自己分配的 dma-buf fd（外部配置）
→ close 分配设备 fd（/dev/dma_heap/xxx、/dev/dri/card0）
```

正确的析构（来自 `1_base_work/day6_malloc_mpp_buffer_type/src/video/decode/mpp_video_decoder.cpp`，2026-12-10 上板验证）：

```cpp
MppVideoDecoder::~MppVideoDecoder() {
    if (decoderCfg) {
        mpp_dec_cfg_deinit(decoderCfg);
    }
    if (decoderCtx) {
        // reset：清掉参考帧和还没取走的帧，帧槽对 buffer 的引用跟着放掉。
        // 不 reset 直接 mpp_destroy：中途销毁时还被当参考帧的 1 块 buffer 永远不回组
        decoderApi->reset(decoderCtx);
        mpp_destroy(decoderCtx);
    }
    if (frameBufferModePtr) {
        frameBufferModePtr->releaseFrameBuffers(); // 先 put 组，再 close 外部 fd
        frameBufferModePtr.reset();                // 设备 fd 在子类析构里 close
    }
}
```

不靠成员变量的析构顺序（声明的逆序）：顺序一改就漏，而且看代码看不出来。

## 为什么必须先 reset（读源码确认）

| 步骤 | 源码 | 发生了什么 |
|---|---|---|
| 帧槽正常放 buffer | `mpp/base/mpp_buf_slot.cpp` 640～662 `check_entry_unused` | 所有"在用"标志都清了才 `mpp_buffer_put(entry->buffer)` |
| 直接 mpp_destroy | 同文件 668～686 `clear_slots_impl` | 发现槽还 `on_used`（参考帧）→ 断言失败 → `mpp_buf_slot_reset` |
| mpp_buf_slot_reset | 同文件 1134～1153 | **只清标志，不 `mpp_buffer_put`**：槽的引用丢了，buffer 引用计数永远不到 0 |
| 之后 put 组 | `mpp/base/mpp_buffer_impl.cpp` 1166～1170 | 组里还有在用的 buffer → 挂到孤儿列表等它回来 → 永远等不到 |
| 官方做法 | `test/mpi_dec_test.c` 834 | 销毁前 `mpi->reset(ctx)` |

实测（RK3588，1080p H.264，来回切 11 次）：不 reset 每切几次多 1 块 4 MB，共多 5 块；加 reset 后不涨。
reset 怎么把参考帧引用放掉没有逐行追（推断：走正常的清标志路径进 `check_entry_unused`），但修前修后对比确认有效。

## RAII 封装的要点

| 句柄 | 删除器调用 | 注意 |
|---|---|---|
| `MppFrame` | `mpp_frame_deinit(&frame)` | 要地址。帧带着一块 buffer 的引用：帧不放，buffer 不回组；组有上限时解码器会等 |
| `MppPacket` | `mpp_packet_deinit(&packet)` | 要地址。`mpp_packet_init` 不复制数据，只记地址和长度 |
| `MppBuffer` | `mpp_buffer_put(buffer)` | 是"引用计数 −1"，到 0 才回组 |
| `MppBufferGroup` | `mpp_buffer_group_put(group)` | 组里还有 buffer 在用不会报错返回，而是变孤儿（只在 syslog 里打印） |
| `MppCtx` | **不要**只用删除器包 `mpp_destroy` | 中途销毁前要先 `reset`，还牵涉组和外部 fd 的顺序 → 写在析构函数里 |

- 句柄类型都是 `void*` 的 typedef，所以写 `std::unique_ptr<void, XxxDeleter>`；删除器只在非空时被调用
- 把帧交给调用方：`outputFramePtr = std::move(framePtr);`，别复制裸句柄后两边都 deinit
- 回调 lambda 捕获 `this`、在别的线程调用：持有者必须先 join 线程再析构

## 外部 buffer（commit 进外部组）

- `mpp_buffer_commit` 时 `info.ptr` 必须是 NULL，否则报 "The ext_dma is not used for userptr"
- ext_dma 分配器 import 不 dup fd，release 只 munmap 不 close（`allocator_ext_dma.c` 第 123 行）→ **fd 归我们 close，而且必须在 group put 之后**
- info change 再来一次时：`mpp_buffer_group_clear(组)` → close 旧 fd → 分配新的 → commit → `MPP_DEC_SET_INFO_CHANGE_READY`
- `mpp_buffer_get_ptr` 第一次调用才 mmap（`mpp/base/mpp_buffer.cpp` 175～176）；MPP 自己的 cache sync 对外部组和不带缓存的组直接跳过（同文件 293～297）→ CPU 读带缓存的 buffer 要自己 `DMA_BUF_IOCTL_SYNC`

## 怎么查有没有漏

1. MPP 的报错走 **syslog**：板子上 `grep "mpp\[进程号\]" /var/log/messages`，或运行时加 `mpp_syslog_perror=1` 打到终端。关键字：`not released`、`clear_slots_impl`、`ref_count`
2. 全系统 dma-buf：`tail -1 /sys/kernel/debug/dma_buf/bufinfo`（`Total N objects, M bytes`）
3. 进程 dma-buf fd：`ls -l /proc/<pid>/fd | grep -c dmabuf`
4. 判断标准：**同一种配置切回来，数字回到同一个值**；漏的话每回来一次多一块（大小 = 一帧 buffer）
5. 监控循环写成板子上的脚本跑（这块板子的 adbd 不回传退出码，Mac 上 `while adb shell ...` 停不下来）
6. RGA 句柄漏：`dmesg | grep "Destroy handle.*when the user exits"`（进程被 kill 时有一两条是正常的）

## 常见错误

| 错误 | 后果 | 改法 |
|---|---|---|
| 中途销毁不 reset | 每次漏 1 块参考帧 buffer，进程退出才回收 | `mpp_destroy` 前 `reset` |
| 先 close 外部 fd 再 put 组 | 组里登记着已关闭的 fd | put 组 → close fd |
| 帧还在别的线程 / 队列里就销毁解码器 | buffer 被引用着，组变孤儿；外部配置下 fd 可能已被 close | 先 join 线程、清队列 |
| 只看程序自己的日志 | MPP 的 `not released` 在 syslog，看不到 | 查 `/var/log/messages` 或 `mpp_syslog_perror=1` |
| 只测"解到 EOS 再退出" | EOS 时 DPB 已空，测不出中途销毁的漏 | 测 m1 限帧数退出、来回切换 |
