# Day 10：学习 gstreamer-rockchip（MPP 的 GStreamer 插件）

## 这一天学什么

RK 平台上的 GStreamer 由三部分组成：

| 组成 | 是什么 | SDK 里的位置 |
|---|---|---|
| ① 标准 GStreamer 1.22.9 | 上游的核心库 + plugins-base/good/bad/ugly | `buildroot/package/gstreamer1/` |
| ② Rockchip 的插件（本日重点） | `gstreamer-rockchip` 仓库：`rockchipmpp`（MPP 编解码）、`rkximage`（X11 显示 dma-buf）、`kmssrc`（抓屏）。板子上实测只装了 `rockchipmpp` 和 `kmssrc`，没有 `rkximage`（推断：板子桌面是 weston，走 Wayland 不走 X11，所以镜像没编它） | `external/gstreamer-rockchip/gst/` |
| ③ 给上游打的补丁 | 让标准元素用上 RGA、dma-buf，例如 `videoconvert` 用 RGA 做格式转换 | `buildroot/package/gstreamer1/gst1-plugins-base/*.patch`（22 个） |

`rockchipmpp` 插件内部调用的就是 `mpp_create → mpp_init → decode_put_packet → decode_get_frame` 这一套 MPP 接口，只是被放进了 GStreamer 的框架里。

> 下文的 SDK 路径都相对于 `/Users/dev/Documents/AV/openedv/Tone_rk358/atk_dlrk3588_linux5.10/`。

## 够用线

| 要学到 | 先不学 |
|---|---|
| 会用 `gst-launch-1.0` 搭出带 `mpp*` 元素的 pipeline，会用 `gst-inspect-1.0` 查参数 | GObject 类型系统的内部实现 |
| 认识 5 个概念：element、pad、caps、buffer、pipeline 状态 | caps 协商的细节、时钟同步 |
| 能把 `gstmppdec.c` 里的每个 GStreamer 回调对应到 MPP 调用 | 从零写一个新插件 |
| 能在自己的程序里用 `appsrc` / `appsink` 接入 GStreamer | `playbin`、`decodebin` 怎么自动选元素 |

## 学习步骤

| 步骤 | 内容 | 文档 / 代码 | 状态 |
|---|---|---|---|
| 1 | 在板子上用起来：`gst-inspect-1.0` 查元素，`gst-launch-1.0` 跑解码、编码 | [doc/1_在板子上用起来.md](doc/1_在板子上用起来.md)、[run_gst_pipelines_on_board.sh](run_gst_pipelines_on_board.sh) | `check` 已上板（2026-12-02）；`decode`、`encode` 两条 gst-launch 还没单独跑 |
| 2 | 写 GStreamer 应用程序：4 个示例，见下面"示例代码" | [src/](src/)、[run_example_on_board.sh](run_example_on_board.sh) | **2026-12-02 上板全部通过**，结果见下面"上板实测" |
| 3 | 读 `gstmppdec.c`、`gstmppvideodec.c`：每个回调对应哪个 MPP 调用 | [doc/3_读mppvideodec源码.md](doc/3_读mppvideodec源码.md) | 2026-12-03 写完，用 gst01 的 `mppdec:5` 日志逐条对过源码 |

## 示例代码

一个程序 `day10_mpp_GStreamer` 里放 4 个示例，[src/main.cpp](src/main.cpp) 按第一个参数分发。难度递增，每个只引入一两个新概念。

运行：`./run_example_on_board.sh <示例> [示例参数]`，示例是 `gst01`～`gst04`，或者 `all`（用默认参数依次跑 4 个）

| 示例 | 源码 | 学什么 | 数据流 |
|---|---|---|---|
| gst01 | [gst01_parse_launch_decode.cpp](src/examples/gst01_parse_launch_decode.cpp) | 最短的 GStreamer 程序：`gst_parse_launch`、状态切换、bus 等 EOS / ERROR | mp4 → qtdemux → h264parse → mppvideodec → fakesink |
| gst02 | [gst02_build_pipeline_by_hand.cpp](src/examples/gst02_build_pipeline_by_hand.cpp) | 手动 `gst_element_factory_make`、`g_object_set`、`gst_element_link`；qtdemux 的动态 pad（`pad-added`）；pad probe 看每帧 buffer 的 caps、PTS、是不是 dma-buf | 同上 |
| gst03 | [gst03_appsink_save_nv12.cpp](src/examples/gst03_appsink_save_nv12.cpp) | `appsink` 把解码结果拿到自己的代码里；`GstSample`、`GstVideoFrame` 读 stride，去掉对齐填充写 .yuv | mp4 → … → mppvideodec → appsink → 本程序 → .yuv |
| gst04 | [gst04_appsrc_encode_h264.cpp](src/examples/gst04_appsrc_encode_h264.cpp) | `appsrc` 把自己生成的帧送进 GStreamer；设 caps、打时间戳、推 buffer、发 EOS | 本程序画的 NV12 → appsrc → mpph264enc → h264parse → .h264 |

目录：

```text
src/
├── main.cpp                    统一入口：gst_init，按 gst01～gst04 / all 分发
├── common/
│   ├── gst_ptr.h               GStreamer 对象的 unique_ptr 别名（自动 unref）
│   └── gst_pipeline_control.*  切 pipeline 状态、等 bus 消息
└── examples/
    ├── gst_examples.h          4 个示例入口函数的声明
    └── gst01～gst04_*.cpp       每个示例一个文件
```

程序只链接 GStreamer 的库，**不链接 MPP**：`mppvideodec`、`mpph264enc` 是运行时 GStreamer 按名字从板子的插件目录加载的。

## 上板实测（2026-12-02，`./run_example_on_board.sh all`，0 个失败）

板子上的 GStreamer 是 **1.22.2**（sysroot 里的头文件和库是 1.22.9，用它编出来的程序在 1.22.2 上能正常跑）。mpp 插件用的是板子出厂的 MPP 库（没设 `USE_NEW_MPP_LIB`）。

| 示例 | 实测 |
|---|---|
| gst01 | 状态依次走 NULL → READY → PAUSED → PLAYING，收到 EOS；解完整个 yequ_640x480.mp4 用了 3344 ms |
| gst02 | qtdemux 动态出现 2 个 pad：`video_0`（video/x-h264，连到 h264parse）、`audio_0`（audio/mpeg，没人接）。mppvideodec 输出 caps：`NV12, 640x480, framerate=30000/1001`；每帧 460800 字节（= 640 × 480 × 1.5）、1 个内存块、**是 dma-buf**。共 7009 帧（和 ffprobe 数出的包数一致），3345 ms，平均 2095.4 fps（`sync=false`，fakesink 不等时间戳） |
| gst03 | Y、UV 平面的 stride 都是 640 字节（640 本身已经对齐，没有填充）。保存 30 帧，**md5 和 ffmpeg 软解的前 30 帧一致**（`f00c5f2bfaf082b2e90711686b15c389`），见下面的核对方法 |
| gst04 | 推 300 帧，输出 317.7 KB。ffprobe：H.264 High profile，1280x720，300 帧，**10 个 I 帧 + 290 个 P 帧**（gop=30 生效） |

一个小发现：第 0 帧的 PTS 是 0.033 秒，不是 0。这个 mp4 的视频流就是从 0.033 秒开始的（ffprobe 看到 `start_time=0.033367`）。

### gst03 的核对方法（在 Mac 上）

```bash
adb pull /userdata/day8_media/yequ_640x480.mp4 /tmp/
# -vsync passthrough：按原样输出每一帧，不补帧、不丢帧（新版 ffmpeg 写作 -fps_mode passthrough，Mac 上是 4.4 只认老写法）
ffmpeg -i /tmp/yequ_640x480.mp4 -vsync passthrough -frames:v 30 -pix_fmt nv12 -f rawvideo -y /tmp/ffmpeg_30.yuv
md5 -q output/gst03_decoded_nv12.yuv /tmp/ffmpeg_30.yuv
```

**坑**：不加 `-vsync passthrough` 时 md5 对不上。逐帧比较发现，像素内容完全一样，只是 ffmpeg 的输出整体往后错了一帧，开头多出一帧重复画面。原因是视频流从 0.033 秒开始，ffmpeg 输出 rawvideo 时默认按恒定帧率补帧，把 0 秒到 0.033 秒补了一帧；MPP 解码这边没有问题。

## 第 3 步的源码地图（行号已核对，SDK 路径 `external/gstreamer-rockchip/gst/rockchipmpp/`）

详细讲解（两个线程、零拷贝、EOS、和 Day 2 对比）见 [doc/3_读mppvideodec源码.md](doc/3_读mppvideodec源码.md)。

| GStreamer 回调 | 位置 | 里面调用的 MPP 接口 |
|---|---|---|
| `start` | gstmppdec.c:243 | `mpp_create`（251 行） |
| `set_format` | gstmppdec.c:350 | 先 `MPP_DEC_SET_PARSER_FAST_MODE`（373 行），再 `mpp_init`（376 行） |
| `handle_frame`（每来一帧码流调用一次） | gstmppdec.c:1018 | `MPP_DEC_SET_EXT_BUF_GROUP`（1044 行），第一帧时启动取帧线程（1053 行），再 `send_mpp_packet`（1073 行） |
| `send_mpp_packet` | gstmppvideodec.c:237 | `decode_put_packet`（245 行） |
| 取帧线程 `loop` | gstmppdec.c:908 | `poll_mpp_frame` → `decode_get_frame`（gstmppvideodec.c:270）；info change 时 `MPP_DEC_SET_INFO_CHANGE_READY`（927 行） |
| `get_gst_buffer` | gstmppdec.c:776 | 把 MPP 输出的帧包成 GstBuffer |
| `rga_convert` | gstmppdec.c:748 | 用 RGA 转格式、旋转 |
