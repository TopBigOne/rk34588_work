---
name: project-n5-status
description: N5 n5_mini_nvr（4 路 mini NVR）的开工决定和进度断点；2026-11-29 晚上 M1～M3 上板跑通，M4 脚本写完、短验证在跑
metadata:
  type: project
---

## 2026-11-29 开工前用户定的（N4 做完后、在新会话里开始 N5）
- **4 路输入：Mac 上编 SRS，4 路走 RTSP**（不是板子上读文件）。SRS 源码 `/Users/dev/Documents/AV/srs`（7.0，`trunk/conf/rtsp.conf`：RTMP 推进去、RTSP 拉出来），Mac 上还没编译过。板子通过 `adb reverse` 连 Mac 上的 SRS（N3 的 `start_rtsp_source_on_mac.sh` 是现成的思路）。接入代码用 N3 第 14 周的 `source/ffmpeg_frame_source`（libavformat，`rtsp://` 和文件同一份代码），N2 已跳过，不用 `RtspReceiver`。
- **2×2 预览：Qt 界面**（照 N4 第 40 周、Day 8：RGA 转 RGBX → QImage）。
- **录像写 U 盘**：用户会插一个 U 盘，录像根目录放到 U 盘挂载点（开工时先 `adb shell mount` / `df` 看挂载在哪、什么文件系统），eMMC 不写录像。
- 会话：N4 的会话太长，N5 开新会话做。

## 2026-11-29 进度：计划已按上面的决定修订（未提交），代码还没开始
- 用户定：**留在 `n0_nvr_mosaic` 分支**做 N5，提交前缀 `[oy_n5_mini_nvr]`；U 盘等 M2 录像前再插。
- `0_计划.md` 改完：输入 = SRS + `FfmpegFrameSource`（重连在 NvrChannel 里自己做），解码 = N10 `MppDecoder` + 新写 `StreamDecodeStage`，预览 = N4 `VideoWidget`；第 9 节有修订汇总。
- H.265 推流（风险 10）：用用户自己编好的 `/Users/dev/Documents/AV/third_lib/FFmpeg-6.0/ffmpeg`（6.0 定制版，FLV 的 HEVC 用 codec id 12，SRS 认、SRS 的 RTSP 能出 H265，源码已核对、没实测），第 A 步 2 路 H.264 + 2 路 H.265 一起验证。其他风险：N3 回收会删到别的通道正在录的段（风险 11）；数据库损坏就退出（风险 12）。
- 板子 11-29 实测：`/userdata` 剩 96 GB，内存 16 GB 无 swap；SRS 只跑过 configure，`objs/srs` 还没编。
- **下一步：第 A 步**（约 8万～12万 token）：编 SRS → `start_rtsp_sources_on_mac.sh` 推 4 路 H.264 → 板子 `probe` 同时拉 4 路 60 秒，记帧数 / 宽高 / CPU / 断线多久返回 Timeout。用户要先看计划再决定开不开始。

## 2026-11-29 下午：第 19、20 周代码写完（未提交、未上板跑流）
- 用户要求先写代码，第 A 步（SRS + probe）还没跑。
- 第 19 周：组件复制 + config + probe + check-config + 声明头文件；板子上 check-config 跑通。第 20 周：NvrChannel、EncodedFrameQueue、StreamDecodeStage、NvrApp、NvrWindow、run/stop。两周都 0 警告，Mac 测试 27 / 46 项全过。
- 细节和待上板命令见 `N5_work/n5_mini_nvr/claude_reference/1_实现记录.md`。
- 下一步：编 SRS → probe → 插 U 盘 → run。

## 2026-11-29 晚上：M1～M3 上板，M4 脚本写完（已提交 e7ab762 及之前）；用户叫停，得空再继续
- 输入改成全走 USB：板子监听 `rtsp://0.0.0.0:855N`，Mac `start_usb_rtsp_pushers.sh` 经 adb forward 推（板子不支持 adb reverse）。配置 `nvr_usb.conf`，录像写 `/tmp/n5_rec`（U 盘还没插）。片源在 `rk_test_data/n5_generated/*.mkv`（无 B 帧）。
- 修了：裸流不能 -stream_loop（改 MKV）、B 帧让录像一帧一段（录像器容错 + 片源用 FFmpeg 6.0 重编）、SPS/PPS 只在 SDP 里时解不出（关键帧前补）、adb shell 不回传退出码。
- M3 完成：检测输入零拷贝（rknn_create_mem_from_fd），总 CPU 87.6% → 72.9%（各 3 次）。性能报告 `doc/性能报告.md` 留给用户写。
- M4：monitor / chaos / run_long_test / plot 脚本、N5_ASAN、N5_FAULT_LEAK_BYTES（慢泄漏开关，位置不告诉用户）都写了、编译过。
- 坑：`strtol` 在 -O2 C++20 下绑 GLIBC_2.38 → 第 22 周板子编译统一 `-include glibc237_compat.h`（第 19～21 周没加，它们没用到 strtol）；后台起程序要 `setsid nohup ... & sleep 1`。
- **停在哪**：15 分钟短验证跑了几分钟就被叫停（monitor 在记、程序正常），没 collect，板子 /tmp 里的数据不要了。板上 n5_mini_nvr、Mac 推流 / chaos 都已停，adb forward 已清。
- 2026-11-30 没板子时做了：第 22 周 Mac 构建 + 单测 292 项过；`plot_monitor_csv.py` 用造的数据验证过（RSS 增长、空档对照、未结束段都对），SVG 加了 viewBox（Chrome 渲染检查过）；第 22 周写进实现记录。11-30 已提交。
- **继续时按顺序**：
  1. 第 22 周目录：`./start_usb_rtsp_pushers.sh start` → `CHAOS_MIN=120 CHAOS_MAX=240 MONITOR_INTERVAL=10 ./run_long_test.sh start 0.25` → 15 分钟后 `stop` + `collect long_test_results/short_validation`，看 summary（RSS 增长、空档和 chaos 对不对得上）。
  2. ASan + 泄漏验证：`BOARD_EXTRA_ENV="N5_FAULT_LEAK_BYTES=4096" ./run_long_test.sh start 0.05 asan` → stop → collect，看 `asan_report.txt` 里有没有我们的源文件（第一次跑 ASan 版，能不能起来没验证过；Mali / Qt / MPP 的泄漏报告可能很多）。
  3. 24 小时：`./run_long_test.sh start 24`，跑完 stop + collect；要不要先插 U 盘、改 `record.root` 问用户。
  4. 第 22 周板上结果补进 `1_实现记录.md`（第 22 周小节已有，只差板上数字）；再提交（前缀 `[oy_n5_mini_nvr]`，代码 / 脚本 / 文档分开，提交完 push）。
- 细节在 `claude_reference/1_实现记录.md`（第 20 周补充、第 21、22 周已写；第 22 周只差板上数字）。

## 估算
- 约 45 万～65 万 token（4 周：第 19 周骨架、第 20 周四路整合是大头；第 22 周的 24 小时运行放后台，跑完再看）。

## 开工时先看
- 计划：`3_one_year_work/N5_work/n5_mini_nvr/claude_reference/0_计划.md`（待用户认可；计划里假设 N2 的接口，要按上面改成 FfmpegFrameSource）
- 约定：`3_one_year_work/0_参考代码编写约定.md`、`0_跨阶段接口.md`
- 复制来源：N0 第 02 周快照（拼图、FrameQueue、MasterClock）、N3 第 14 周快照（storage/、source/）、N10 第 18 周快照（检测、事件录像）、N4 第 40 周快照（Qt 界面写法、glibc 2.38 的坑：别用 strtoll/sscanf）
- N3、N10 都还没上过板，N5 是它们第一次上板，先单独确认能跑

相关：[[project-n0-status]]、[[feedback-token-budget]]、[[feedback-rtsp-use-only]]
