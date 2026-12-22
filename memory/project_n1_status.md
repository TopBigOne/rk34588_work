---
name: project-n1-status
description: N1 自写 RTSP 服务端：2026-12-10 用户决定开始做（推翻 11-20 的“跳过 N1”），四周参考代码已写完并提交、Mac 上测过，未上板
metadata:
  type: project
---

2026-12-10 用户说“我要开始 N1 的 work 了”，让 Claude 补齐 `3_one_year_work/N1_work/n1_rtsp_server/claude_reference/` 下第 03～06 周四个快照（M1 信令、M2 RTP 打包、M3 H.265 + 摄像头、M4 多客户端 + 故障注入）。

**Why:** 11-20 曾定“RTSP 不自己写、跳过 N1/N2”（见 [[feedback-rtsp-use-only]]），现在用户改主意要做 N1。

**How to apply:**
- 状态（2026-12-10）：四个周目录交叉编译、Mac 编译都是 0 警告；Mac 上跑服务端 + `tools/check_rtp_stream.py`/ffmpeg 测过（数字见 `claude_reference/1_实现记录.md`）。**没上板；2026-12-10 已提交并 push**，用户自己的工程在 `n1_rtsp_server/` 根目录，Claude 不动。
- 待上板清单在 `1_实现记录.md`“没验证的”一节：板上整体、MPP 编的 out_720p.h265、摄像头延迟、ffplay 保活 OPTIONS、PAUSE、VLC RTCP、live555 抓包对照。
- 架构和计划的偏差（StreamSender 用回调、HubSubscriberSource、故障注入在 common 层等）也在 `1_实现记录.md`。
- 提交前缀 `[oy_n1_rtsp_server]`（2026-12-10 用户定）。周计划第 03～06 周的“⏭ 跳过”已改成进行中 / 未开始（2026-12-10）。
- 2026-12-10：第 03 周 M1 工程 `rtsp_server_m1/` 骨架已提交到 `oy_n1_rtsp_server_m1`（代码 caaf9ab、脚本 1269d00）并 push，建了 origin 上游；`src/main.cpp` 还是 Hello World，RTSP 信令代码用户还没写。
- 2026-12-16：用户写完 M1 信令代码，Claude review 后按用户要求改了“必须改”的几项（SDP 三处字符串、声明和定义不一致、back() 判空、fd>=0、pragma once），又把 strtoul/atoi 换成 std::from_chars（GLIBC_2.38 老坑，见 [[project-n0-status]]）。**上板通过**：板上服务器 + Mac ffprobe 经 adb forward，OPTIONS/DESCRIBE/SETUP/PLAY 全 200，SDP profile-level-id=42C028。**已提交并 push：代码 d5364c2、脚本 647576c（启动前 killall 旧进程）**；“建议改”（命名、Content-Length 上限、Doxygen）留给用户；TEARDOWN 没在板上测。
- 2026-12-16 晚：开始 M2。**用户定：不另开工程，直接在 `rtsp_server_m1` 里做；只手敲 rtp 的 3 个 .cpp**（rtp_header、interleaved_frame、rtp_packetizer），其余 Claude 复制 / 改好（stream_sender、access_unit、nal_unit、frame_pacer、m2 入口、rtsp_session 接发送线程、CMake、main 默认 m2），3 个 .cpp 是带 TODO 的占位。用参考 .cpp 临时替换在 Mac 上验过：1803 帧 60.07 秒、NAL 逐字节相同。手敲顺序见 `rtsp_server_m1/doc/01_M2手敲流程.md`。都没提交。
- 2026-12-16 深夜：用户敲完 3 个 .cpp，review 出 3 个必须改（时间戳的右移 `>>` 写成了 `&`、单 NAL 包后少 return、FU header 的 E 位用了 isFirstFragment），用户改完；Mac 上 check_rtp_stream.py 全部检查通过（42781 包 / 1803 帧 / 60.07 秒 / 时间戳差全 3000 / 1876 NAL 逐字节相同）。Mac 8554 被 adb forward 占着，测试用临时目录副本改 18554。下一步：上板 ffplay 看画面；建议改（Doxygen 补全、删占位注释、H.265 分支注释）用户还没改；都没提交。
- 2026-12-17：**M2 上板验收通过**。板子发的流 check_rtp_stream.py 全部检查通过（数字同 Mac），用户 ffplay 看到画面可以播放。M2 代码、文档、CLAUDE.md（新增“最高原则：one year work 主线，先骨骼后肌肉”+ 谁敲代码）都还没提交。下一步：提交（代码 / md 分开）→ M3。
- 2026-12-17 晚：M2 代码、文档都已提交（6ed1b94 起，见 git log）。**开始 M3**：Claude 把 M3 框架移植进 `rtsp_server_m1`（source/、camera/、encoder/、m3 入口、CMake 只在 aarch64 编摄像头），按新分工留 6 处给用户敲（文件源 readNextAccessUnit、runSendLoop 读帧 + 时间戳、packetizeNal 分支、packetizeH265Fu、buildSdp H.265 分支、摄像头源 readNextAccessUnit），手敲文档 `rtsp_server_m1/doc/02_M3手敲流程.md`（先规则后参考代码）。用参考代码临时替换在 Mac 上验过：H.265 测试文件（VideoToolbox 720p 600 帧，有 B 帧）631 NAL 逐字节相同；aaa.264 走 m2 入口和 M2 结果完全一样；交叉编译 0 警告。完整版备份在 scratchpad `m3_full_src/`（会话临时目录，可能被清）。板子当时没连（adb devices 为空），`/dev/video22`、`out_720p.h265` 还没确认。都没提交。下一步：用户敲 6 处 → Mac 验 → 上板验收（含延迟表）。
- 2026-12-18：用户敲完 6 处。上板时 STREAMON 报 EPERM，原因是开机没认到传感器（dmesg `check rkisp_mainpath link or isp input`，子设备里没有 imx415）；断电重插排线后认到 `m00_b_imx415 3-001a`，`/dev/video22` 仍是 rkisp_mainpath。**M3 上板验收通过**：`m3 camera h264`、`m3 camera h265` 推流 ffplay 画面都正常（H.265 延迟体感偏大，推断是 Mac 上 ffplay 软解 HEVC 帧线程缓冲）。**用户决定跳过延迟测量（02_M3手敲流程.md 第 ⑤ 项的表没填）**，直接提交：代码 0c92ac8、文档 81b92a6。`m3 file`（H.265 文件源）没单独上板跑。代码里留了用户的 `todo 90000 时间戳不理解` 注释和循环前的“要点”提示块，没清理。下一步：M4（多客户端 + 故障注入）。
- 2026-12-22：**用户要改学法：不再研究 RTSP 协议细节，想用 ireader/media-server 库（librtp + librtsp）快速能用**，N1、N2 都涉及。源码在 `/Users/dev/Documents/AV/third_lib/media-server` 和 `third_lib/sdk`（不需要 avcodec）。Claude 用 rk3588-toolchain.cmake 交叉编译通过：要编 librtp（source/payload/rtpext）、librtsp（source/client/server/sdp，不编 server/aio 和 utils）、libflv/source、sdk 的 libhttp（http-parser、http-reason、rfc822-datetime、http-header-*）和 base64.c、digest/md5.c；link_check 链接通过，是 aarch64 ELF。库不开 socket，网络收发要自己写。**板子没连，没上板跑**（adb 只看到手机 R5CWA1RSV3T，不要往它 push）。用户定：**保留手写的 `rtsp_server_m1`，另开 `n1_rtsp_server/rtsp_server_lib/`**。Mac 验证通过（scratchpad `ms_mac/probe.cpp`，单文件约 270 行，会话临时目录可能被清）：aaa.264 → 库生成 SDP（42C028）+ RTP 打包，TCP interleaved，ffmpeg 拉流 60.2 秒、1803 帧、1876 NAL 逐字节相同、42135 个 RTP 包。要点：`ongetparameter` 回调必须给（库不判空）；客户端经 TCP 发的 `$` RTCP 库不处理，要自己跳过（这次 ffmpeg 一个也没发，跳过逻辑没被触发过）；`h264_is_new_access_unit` 会把 SPS/PPS 也判成新帧开头，分帧要加“当前帧已有 slice”条件。下一步：建 rtsp_server_lib 工程。
- 2026-12-22 晚：**用户定：N1、N2 都直接用 media-server 库**，理由“先会用 RTSP、快速反馈建立信心，再研究协议细节（像先会用 OkHttp 再研究 HTTP）”。Claude 写了 `3_one_year_work/N1_work/RTSP技术知识点总结.html`（三层：会用 / 能调试 / 协议细节，标了 M1～M3 已手写过的项），并在 N1、N2 的 `0_计划.md` 开头加了说明。都没提交。下一步：建 `rtsp_server_lib` 工程 → 上板 ffplay 验收。
- 2026-12-18：用户敲完 M3 的 6 处，review 后改了必须改的几项（packetizeNal 的 H.265 分支、buildSdp H.265 分支、captureTimeUs 类型 ino64_t→int64_t、fmtp 用 ; 分隔）。Mac 验证：aaa.264（m2）、test_720p.h265 都全部检查通过；板上 out_720p.h265 全部通过（11786 包 / 1803 帧 / 1958 NAL 逐字节相同）。**用户自己验收了摄像头 h264、h265，都有画面**。延迟表没测。板上 M2 回归没跑完（用户拔了板子），**用户定：做 M4 时一起回归**。新增文档 `rtsp_server_m1/doc/x265_H265_NALU源码导读.md`、`h265_nalu.html`（第 1 节是“一个 NAL 单元长什么样”，用户嫌原版看不懂后补的）。M3 代码、文档都没提交。下一步：提交 M3（等用户说）→ M4。
