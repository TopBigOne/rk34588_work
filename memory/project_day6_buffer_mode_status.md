---
name: project-day6-buffer-mode-status
description: 2026-12-10 day6_malloc_mpp_buffer_type（day8 播放器 + MPP 输出图像内存 4 种配置，策略模式）已在 master 上完成并上板全部通过：md5 一致、画面正常、切换泄漏已修（销毁前 reset，c40bfc3）；经验写成 skill mpp-raii-lifecycle（256ff51）；测试视频 /data/av/jar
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

## 2026-12-10 晚：namespace + std::function 重构（直接在 master 上）
- 用户先问了 namespace、std::function、lambda（都在够用线以内）；用户看不懂表里嵌 lambda，选了方案 B：有名字的函数，表里填函数名。
- m1、m3 各一个命名空间：m1::runDecodeVideoToNv12、m3::runPlayAudioOnly（原 runM1DecodeVideoToNv12、runM3PlayAudioOnly）。
- main.cpp：MilestoneCommand{name, minArgCount, std::function<int(int, char **)> runCommand} + kMilestoneCommands 表，代替 if 串；表里是 runM1FromCommandLine、runM3FromCommandLine。加里程碑 = 写一个函数 + 表里加一行。
- 20 个 .cpp 里文件内用的 static（kTag、工具函数）都换成匿名命名空间；类里的 static constexpr 成员不动。.clang-format 是 NamespaceIndentation: All，里面要缩进一层。
- 每个文件因此多了 3 行，SVG 生成脚本里 49 处行号逐条核对后更新，4 张 SVG 重新生成（只有数字变）。
- 提交：代码 88de04f、文档 dd2e67f，在 master 上，已 push。编译 0 警告，**未上板**。Mac 上的 clang-format（depot_tools 里的）不能用，格式是脚本按规则缩进的，建议用户在 CLion 里格式化确认。

## 2026-12-10 22:30 上板验证（板子 3a6aff9a20ba7de4，USB）
- 视频源用户定了：/data/av/jar/jar_1～4.mp4（见 [[feedback-default-test-media]]），用 jar_1 测。代码里 kDefaultMediaPath 还是 yequ，没改。
- 第 1 步通过：/dev/dma_heap 有 cma、cma-uncached、system、system-dma32、system-uncached、system-uncached-dma32。
- 第 2 步通过：m1 前 300 帧 4 种配置 md5 全是 cdb26136d098bf8bc4aca983cb5cda92（933120000 字节）。比完用户让删了（板子 /userdata/m1_*.nv12 已删）。
- m1 速度（CPU 读帧写文件）：纯内部 141.7 fps（system 带缓存）、半内部 60.9、外部 dma-heap 59.0（都是 system-uncached）、DRM dumb 78.3。
- dma_heap_debug：MPP 日志走 syslog，要加 mpp_syslog_perror=1 才打到终端。4 种配置都有 1 次 0:0 + 1 次 2:2（MPP 自己其他用途）；半内部多 1 次 0:0（我们的组 → system-uncached）；纯内部不多开（推断：和已开的 2:2 共用分配器，速度数据支持带缓存）。
- 第 3 步部分通过：播放器 --no-audio 每种配置各启动一次（PLAYER_SCREENSHOT_PATH 截图），4 种画面正常、日志无 E；统计：纯内部 9 块、内部组 56.4 MB；DRM dumb 组 24 块、自己分配 95.6 MB、内部组 18.6 MB。
- 第 4 步（来回切 10 次）：第一轮查出慢性泄漏（11 次切换多留 5 块 4 MB）。原因：中途销毁解码器时 MPP 帧槽里还有参考帧引用 buffer（syslog /var/log/messages：clear_slots_impl 断言、group deinit not released、ref_count 3）。修法：~MppVideoDecoder 里 mpp_destroy 前先 decoderApi->reset（同 mpi_dec_test.c）。修后 m1 4 种配置 syslog 0 条、md5 不变；播放器再切 10 次 dma-buf 不涨。文档 6.3、SVG 释放框已更新。Day 6 上板清单全部通过。
- 上板验证方法：板子上 /tmp/day6_switch_run.sh 启动播放器（--no-audio）+ 每 2 秒记 fd 和 /sys/kernel/debug/dma_buf/bufinfo；MPP 错误看 /var/log/messages（或 mpp_syslog_perror=1）。RGA 4G 问题没出现。
- 实测已写进 doc/1_四种内存配置.md（5.1 统计实测表、6 验证结果、6.1 m1 速度、6.2 dma_heap_debug、7 视频源）。
- 发现：mpp_buffer_group_unused 对内部组返回"上限 − 正在用"（mpp_buffer.cpp 394～400），所以半内部显示"空闲 20 块"比组里 9 块还多；用户让改：mpp_video_decoder.cpp 第 197 行注释、FrameBufferStats::groupUnusedCount 注释改准，界面半内部显示"离上限还差 N 块"、外部显示"空闲 N 块"，上板截图确认（半内部 9 块时显示离上限还差 18）。

## 2026-12-10 收尾：提交和 skill
- 提交（都在 master，已 push）：9344d36 代码（空闲块数注释 + 界面文字）、396ac6d 文档（上板实测）、0ed84f9 记忆；c40bfc3 代码（~MppVideoDecoder 先 reset 再 mpp_destroy）、2980625 文档（6.3 泄漏的测法、原因、修法 + SVG 释放框加 reset）、d4cf8d5 记忆。
- 用户问了泄漏原因：mpp_buf_slot.cpp 的 clear_slots_impl（668～686）发现参考帧槽还 on_used → mpp_buf_slot_reset（1134～1153）只清标志不 mpp_buffer_put → buffer 引用永远不到 0 → 组变孤儿（mpp_buffer_impl.cpp 1166～1170）。reset 怎么放引用没逐行追（推断）。
- 用户让把发现和 MPP + C++ RAII 注意事项写成 skill：.claude/skills/mpp-raii-lifecycle/SKILL.md（256ff51）。按 token 预算没跑子助手对照测试，源码行号逐条核对过。
- Day 6 主线完成；下一步可以从当天"以后再挖"挑，或回到 N1 等主线。

## 2026-12-10 晚：BufferTest 图标、选择视频弹窗
- 桌面第 2 页加了 BufferTest 图标（install_app_on_board_with_mac.sh 装，board/start_buffertest.sh 启动，默认播 jar_1，带声音）；程序通过 systemui_client 让桌面隐藏 / 显示。提交 650df38 代码、165d1e4 脚本。
- 界面：内存配置按钮在右上角，下面「选择视频」弹窗（video_file_dialog），列当前文件所在目录的视频，确定后用当前内存配置从头播。用户上板点过，jar_1 → jar_2 正常。
- 实测换文件 / 换配置：进程 dma-buf 一直 22～23 个，退出后全系统剩 4 个，没泄漏。
- 坑 1：adb 启动的播放器会被 systemui 盖住（只有图标启动的它才让位），截图前 `killall systemui sysvolume`，测完 `setsid /etc/init.d/S50systemui start`。
- 坑 2：界面「MPP 内部组总量：现在」只加不减，是 MPP 的 bug：mpp_buffer_impl.cpp put_buffer 第 290 行 clear_buffer_info 先把 size 清 0，第 299、303 行再用 buffer->info.size 去减（减的是 0）。不是泄漏。这行界面文字改名还是换成 dma-buf 数，用户还没定；文档里也还没写这段。
