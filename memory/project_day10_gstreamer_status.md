---
name: project-day10-gstreamer-status
description: Day 10 学 gstreamer-rockchip 的进度：分支 day10_mpp_GStreamer，第 1 步文档和脚本写好未上板
metadata:
  type: project
---

2026-12-01 用户说 gstreamer-rockchip 是"最关心的"，建了 `1_base_work/day10_mpp_GStreamer/`，让我建分支并放学习文档和代码。

- 分支 `day10_mpp_GStreamer`（用户写的名字带空格，git 不允许，去掉了空格），从 n0_nvr_mosaic 的 HEAD（12d3219）拉出；注意另有一个无关的旧分支 `day10_nvr_identity`
- 学习路线 4 步：① 板上 gst-launch/gst-inspect 用起来 ② 最少概念 + GstVideoDecoder 基类 ③ 读 gstmppdec.c / gstmppvideodec.c 对应 MPP 调用 ④ appsrc/appsink 接进自己的程序。总览和源码地图在该目录 README.md
- 已写：README.md、doc/1_在板子上用起来.md、run_gst_pipelines_on_board.sh（gst-launch 命令）；4 个 C++ 示例合成一个程序 day10_mpp_GStreamer（src/main.cpp 按 gst01～gst04/all 分发，示例在 src/examples/），CMake 交叉编译 0 警告，run_example_on_board.sh gst01 上板运行。2026-12-01 已提交并 push。**2026-12-02 上板：check 通过（板子 GStreamer 1.22.2，有 rockchipmpp、kmssrc，无 rkximage），./run_example_on_board.sh all 4 个示例全部通过**，gst03 的 30 帧 md5 和 ffmpeg 软解一致（ffmpeg 要加 -vsync passthrough，否则流从 0.033s 开始会补一帧导致错位），gst04 300 帧 10 I + 290 P。实测已写进 README 并提交；doc/1 的 decode、encode 两条 gst-launch 还没单独跑；2026-12-01 时 adb 看不到板子
- mpp 插件默认用板子出厂的 MPP 库（USE_NEW_MPP_LIB=1 才切到 /userdata/mpp_build/lib）；出厂库实测能用，新库没试
- SDK 源码在 /Users/dev/Documents/AV/openedv/Tone_rk358/atk_dlrk3588_linux5.10/external/gstreamer-rockchip，GStreamer 1.22.9

**How to apply:** 板子接上后先跑 `./run_gst_pipelines_on_board.sh check`，确认镜像里有 GStreamer，再把实测填进 doc/1 第 5 节；然后写第 2、3 步。相关：[[project-n0-status]]
