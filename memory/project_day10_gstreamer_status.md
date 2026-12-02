---
name: project-day10-gstreamer-status
description: Day 10 学 gstreamer-rockchip 的进度：分支 day10_mpp_GStreamer，三步主线 2026-12-03 都做完并提交
metadata:
  type: project
---

2026-12-01 用户说 gstreamer-rockchip 是"最关心的"，建了 `1_base_work/day10_mpp_GStreamer/`，让我建分支并放学习文档和代码。

- 分支 `day10_mpp_GStreamer`（用户写的名字带空格，git 不允许，去掉了空格），从 n0_nvr_mosaic 的 HEAD（12d3219）拉出；注意另有一个无关的旧分支 `day10_nvr_identity`
- 学习路线 4 步：① 板上 gst-launch/gst-inspect 用起来 ② 最少概念 + GstVideoDecoder 基类 ③ 读 gstmppdec.c / gstmppvideodec.c 对应 MPP 调用 ④ appsrc/appsink 接进自己的程序。总览和源码地图在该目录 README.md
- 已写：README.md、doc/1_在板子上用起来.md、run_gst_pipelines_on_board.sh（gst-launch 命令）；4 个 C++ 示例合成一个程序 day10_mpp_GStreamer（src/main.cpp 按 gst01～gst04/all 分发，示例在 src/examples/），CMake 交叉编译 0 警告，run_example_on_board.sh gst01 上板运行。2026-12-01 已提交并 push。**2026-12-02 上板：check 通过（板子 GStreamer 1.22.2，有 rockchipmpp、kmssrc，无 rkximage），./run_example_on_board.sh all 4 个示例全部通过**，gst03 的 30 帧 md5 和 ffmpeg 软解一致（ffmpeg 要加 -vsync passthrough，否则流从 0.033s 开始会补一帧导致错位），gst04 300 帧 10 I + 290 P。实测已写进 README 并提交；doc/1 的 decode、encode 两条 gst-launch 还没单独跑；2026-12-01 时 adb 看不到板子
- **2026-12-03 第 3 步写完**：doc/3_读mppvideodec源码.md（三层类、两个线程、零拷贝 dup(fd)+mpp_buffer_inc_ref、codec_data 作 extra data、EOS 流程、和 Day 2 对比），用 gst01 的 GST_LOG_LEVEL=5 日志逐条对过；线外 6 条记在 doc/我不理解的代码.md。坑：板上插件和 SDK 源码版本号都是 1.14.4，但日志行号对不上（不同提交），按函数名对
- mpp 插件默认用板子出厂的 MPP 库（USE_NEW_MPP_LIB=1 才切到 /userdata/mpp_build/lib）；出厂库实测能用，新库没试
- SDK 源码在 /Users/dev/Documents/AV/openedv/Tone_rk358/atk_dlrk3588_linux5.10/external/gstreamer-rockchip，GStreamer 1.22.9

**How to apply:** 主线已完成；下一步由用户从 doc/我不理解的代码.md 挑一两条深挖（推荐 PTS 配对），或单独跑 doc/1 的 decode、encode。相关：[[project-n0-status]]
