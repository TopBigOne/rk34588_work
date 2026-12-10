---
name: project-day6-buffer-mode-status
description: 2026-12-10 新开 day6_malloc_mpp_buffer_type：day8 播放器 + 解码器输出图像内存 4 种配置弹窗切换（策略模式）；代码、文档、脚本已提交（4a63cdd、7c437f5、13f7e7c），未上板；视频源用户待定
metadata:
  type: project
---

## 用户定的事（2026-12-10）
- 目录 1_base_work/day6_malloc_mpp_buffer_type（用户自己建的），仿 day8_qt_player 写播放器，Qt 里加配置选 MPP 解码器输出图像内存的分配方式。
- 《MPP 开发参考》3.3.2 的 3 种模式，用户要求第 3 种（纯外部）dma-heap 和 DRM dumb **两种都要**，合起来算 **4 种配置**，Qt 里用**弹窗**列出 4 种。
- 切换方式：选了就从当前位置重开（删掉整个 PlayerController 重建）。完整复制 day8（带声音）。
- 分支：从 master 新开 `day6_malloc_mpp_buffer_type`。N1 M1 的 4 个暂存文件和 memory/project_n1_status.md 的修改是从 oy_n1_rtsp_server_m1 带过来的，提交 day6 时用 `git commit -- 路径` 只提 day6 的。
- **视频源用户还没说**（"会从本地开发板获取，晚一点再告诉你"），现在默认 /userdata/day8_media/yequ_640x480.mp4。

## 现状（2026-12-10）
- 代码写完，交叉编译 -Wall -Wextra -Wshadow 0 警告；**未上板、未提交**。
- 去掉了 day8 的 systemui 对接（RemoteObjects）、桌面图标安装脚本、board/、assets/、根目录 Hello World main.cpp。
- 关键实现：MppVideoDecoder::handleInfoChange 按配置分三路；ExternalDmaBufPool（dma-heap 先试 system-uncached 再 system；DRM dumb 4096 字节一行 bpp 8）；commit 用 EXT_DMA、ptr 必须 NULL；MPP 不 close 外部 fd → 析构顺序 mpp_destroy → group_put → close fd。
- 统计：mpp_buffer_total_now 只算内部组（外部 commit 不算），输出帧去重数 buffer 块数。
- 文档 doc/1_四种内存配置.md 里有上板验证清单（4 种配置 m1 前 300 帧 md5 应一致等）。
- 2026-12-10 adb 只看到 R5CWA1RSV3T（三星手机，不是板子）。

## 2026-12-10 晚：4 张 SVG + 文档 + 代码自查修正
- 用户要求在 doc/ 画 4 张 SVG（每种配置一张，讲零拷贝、mmap，"当项目工程做"）。生成脚本 doc/img/buffer_modes/generate_buffer_mode_svgs.py（自带文字溢出、箭头穿框检查），输出 mode1～4_*.svg；4 张都用 headless Chrome 分片渲染看过。文档第 5 节嵌入图 + 零拷贝/mmap 结论表。
- 读源码确认：类型只是请求，有 /dev/dma_heap 时 ION、DRM 都走 dma-heap；纯内部 = system（带缓存），半内部 = system-uncached；缺 heap 时翻转 CACHABLE 标志退到别的 heap。上板用 dma_heap_debug=1 看 "open heap type 请求:实际"（配置 1 应 2:2，配置 2 应 0:0）。
- 自查修掉：代码注释里"DRM 类型"会误导（实际是 dma-heap）；m1 读带缓存 buffer 没做 cache sync → 加了 syncDmaBufForCpuRead（DMA_BUF_IOCTL_SYNC），重新编译 0 警告。
- 仍是推断：VPU 的 fd→IOMMU 地址（内核）、Qt 窗口 wl_shm + weston 合成复制、/dev/dma_heap 实际有哪些 heap。

## 2026-12-10 晚：用户要求改成策略模式 + 分目录
- 用户要求：不只用枚举，改成"策略模式 + 抽象类 + 4 个实现类，流程在父类、细节在子类"；随后又要求 src/video 分类。
- 现状：枚举改名 FrameBufferModeKind（只当编号用）；抽象类 FrameBufferMode（setUpFrameBuffers 5 步模板方法、releaseFrameBuffers、createFrameBufferMode 工厂）；
  internal/ 下 PureInternal、HalfInternal；external/ 下中间抽象类 ExternalFrameBufferMode（建外部组/分配 24 块/commit/close）+ DmaHeap、DrmDumb 两个子类（只实现 openAllocatorDeviceIfNeeded、allocOneDmaBuf）。删了 ExternalDmaBufPool。
  src/video 分成 decode/、convert/、frame_buffer_mode/{internal,external}/。CLion cmake 编译 0 警告，未上板未提交。
- 编译要用 CLion 自带 cmake（/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake）；Homebrew cmake 重新配置会让 AutoMoc 失败。
- doc/1_四种内存配置.md 第 3 节已按新结构重写；4 张 SVG 已按新类结构更新（每张多一个"子类"方框、身份证加"代码里是哪个类"），4 张都渲染检查过。

## 2026-12-10 提交
- 代码 4a63cdd、文档（md + 4 张 SVG + 生成脚本）7c437f5、脚本 13f7e7c，分开提交。**未上板**，下一步等用户给视频源、连板子，按 doc/1_四种内存配置.md 第 7 节清单验证。
- 2026-12-10：day6_malloc_mpp_buffer_type 已用 --no-ff 合并到 master（dfeae7c）并 push；之后 Day 6 上板验证可以直接在 master 上继续，或者再从 master 开新分支。
