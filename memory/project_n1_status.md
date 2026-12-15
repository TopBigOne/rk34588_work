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
