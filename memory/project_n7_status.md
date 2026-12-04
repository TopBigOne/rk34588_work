---
name: project-n7-status
description: N7 HTTP-FLV/HLS 参考代码进度：第 33、34 周都写完，M1/M2 已上板，M3/M4 待上板，未提交
metadata:
  type: project
---

2026-11-29：N7（`3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/`）第 33 周（M1 FLV、M2 HTTP-FLV）和第 34 周（M3 HLS、M4 Android ExoPlayer）的参考代码都写完了。交叉编译 0 警告，Mac 测试全部通过。M1、M2 已上板，用 curl 验证过。M3、M4 和浏览器播放还没验证（写这条时板子已断开）。**还没提交。**

**Why:** N11、N12 只有计划没有代码，摄像头也拆了，所以 N7 的码流来源用文件（`/userdata/av/n7_gop30_1080p.h264`，GOP 30，由板子的 ffmpeg 用 libx264 生成）。整个程序不依赖 MPP。

**How to apply:** 继续 N7 时先看 `claude_reference/1_实现记录.md` 的"待上板"清单；板子上先跑 `prepare_test_stream_on_board.sh`（文件已经生成过的话可以跳过）。[[project-n5-status]]
