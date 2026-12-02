# 第 3 步：读 mppvideodec 的源码（gstmppdec.c + gstmppvideodec.c）

> 2026-12-03。源码在 SDK 的 `external/gstreamer-rockchip/gst/rockchipmpp/`，本仓库里有一份：`rk_code/external/gstreamer-rockchip/gst/rockchipmpp/`。
> 文中的行号都是这份源码的行号，已经逐个核对过。
> 板上日志是用 `GST_LOG_LEVEL=5 ./run_example_on_board.sh gst01` 实测的，完整日志在 `output/gst01_mppdec_debug5.log`（35085 行，不提交）。

## 这一步干了什么

把 `mppvideodec` 这个元素拆开来看：GStreamer 什么时候调它的哪个函数，这个函数里又调了哪个 MPP 接口。读完以后，看到 gst01 里的 `mppvideodec`，就能说出它内部是 Day 2 写过的哪几步。

- **输入**：gst01 的 pipeline（`filesrc ! qtdemux ! h264parse ! mppvideodec ! fakesink`），解码 `/userdata/day8_media/yequ_640x480.mp4`
- **输出**：一张"GStreamer 回调 → MPP 调用 → 板上日志"的对照表，和 Day 2 `mpi_dec_light.cpp` 的逐项对比
- **技术点**：
  - MPP：`mpp_create` / `mpp_init` / `decode_put_packet` / `decode_get_frame` / info change / `MPP_DEC_SET_EXT_BUF_GROUP` / EOS 包
  - GStreamer：`GstVideoDecoder` 基类的回调（`start`、`set_format`、`handle_frame`、`finish`、`stop`）、pad task（元素自己开的线程）、`GstMemory` 包装 dma-buf fd
  - Linux：`dup(fd)` 复制文件描述符
- **业务场景**：用 GStreamer 做播放器、NVR 时，解码出问题（卡住、花屏、内存涨），要能打开 `GST_DEBUG=mpp*:5`，看日志定位到插件里哪个函数、哪个 MPP 调用

## 够用线

| 学到 | 先不学（只记一句，记进 [我不理解的代码.md](我不理解的代码.md)） |
|---|---|
| 每个 GStreamer 回调对应哪个 MPP 调用 | `G_DEFINE_ABSTRACT_TYPE` 这些 GObject 宏怎么生成类型 |
| 两个线程：谁送码流、谁取图像 | `gst_mpp_dec_get_frame` 里按 PTS 配对的算法细节 |
| 解码出来的图像怎么零拷贝交给下游 | AFBC 压缩格式、隔行扫描（interlace） |
| 结束时 EOS 怎么从 GStreamer 传进 MPP、再传回来 | RGA 转换（`rga_convert`）的内部实现 |

## 1. 三层类：谁负责什么

```
GstVideoDecoder          GStreamer 自带的视频解码器基类（gst-plugins-base）
   │                      负责：收 buffer、拆帧、排队、时间戳、caps 协商。子类只填回调
   ▼
GstMppDec                gstmppdec.c，所有 MPP 解码器共用（抽象类，不能直接创建）
   │                      负责：MPP 生命周期、开取帧线程、把 MPP 帧包成 GstBuffer
   ├─▶ GstMppVideoDec     gstmppvideodec.c，H.264/H.265/VP8/VP9/AV1/MPEG
   │                      负责：怎么送一个包、怎么取一帧、怎么发 EOS
   └─▶ GstMppJpegDec      gstmppjpegdec.c，JPEG（本步不看）
```

回调是在 `class_init` 里登记的（"把函数指针填进类的函数表"）：

| 登记位置 | 登记了什么 |
|---|---|
| gstmppdec.c:1192～1198 | 基类 `GstVideoDecoder` 的回调：`start`、`stop`、`flush`、`drain`、`finish`、`set_format`、`handle_frame` |
| gstmppvideodec.c:372 | 又把 `set_format` 换成自己的（先判断编码格式，再调回 gstmppdec.c 的那个） |
| gstmppvideodec.c:374～379 | GstMppDec 自己定义的 5 个回调：`startup`、`get_mpp_packet`、`send_mpp_packet`、`poll_mpp_frame`、`shutdown` |

所以读代码的顺序是：**gstmppdec.c 管流程，遇到 `klass->xxx(...)` 就跳到 gstmppvideodec.c 看具体实现**。

## 2. 总表：GStreamer 回调 → MPP 调用 → 板上日志

| 时机（谁触发） | 函数 | 调用的 MPP 接口 | 板上日志（gst01 实测） |
|---|---|---|---|
| pipeline NULL→READY（我们调 `gst_element_set_state`） | `gst_mpp_dec_start`（gstmppdec.c:243） | `mpp_create`（251） | `0.021 s starting` / `started`，主线程 |
| 上游第一次发来 caps | `gst_mpp_video_dec_set_format`（gstmppvideodec.c:170）→ `gst_mpp_dec_set_format`（gstmppdec.c:350） | caps 名 → `MppCodingType`（gstmppvideodec.c:180）；`MPP_DEC_SET_PARSER_FAST_MODE`（373）；`mpp_init(ctx, MPP_CTX_DEC, AVC)`（376）；`MPP_DEC_SET_DISABLE_ERROR`（383） | `0.026 s setting format: video/x-h264, stream-format=avc, ..., codec_data=(buffer)014d401e...` |
| 每来一帧码流（第一帧时多做几件事） | `gst_mpp_dec_handle_frame`（gstmppdec.c:1018） | 第一帧：建 buffer group 并 `MPP_DEC_SET_EXT_BUF_GROUP`（1044）；`startup` 送 codec_data（gstmppvideodec.c:205～209）；开取帧线程（1053） | `0.027 s handling frame 0`，`0.028 s starting decoding thread` |
| 同上，每一帧 | `send_mpp_packet`（gstmppvideodec.c:237） | `mpp_packet_init`（232）→ `decode_put_packet`（245） | `handling frame N`，共 **7009** 条 |
| 取帧线程，循环跑 | `gst_mpp_dec_loop`（gstmppdec.c:908）→ `poll_mpp_frame`（gstmppvideodec.c:259） | `MPP_SET_OUTPUT_TIMEOUT`（267）→ `decode_get_frame`（270） | 第一帧是 info change：`0.029 s applying NV12 640x480 (640x480)` |
| 取到 info change 帧 | 同上，gstmppdec.c:926～928 | `MPP_DEC_SET_INFO_CHANGE_READY`（927） | `video info changed` |
| 取到正常帧 | `gst_mpp_dec_get_gst_buffer`（gstmppdec.c:776） | `mpp_frame_get_buffer`（794）→ `mpp_buffer_get_fd`、`mpp_buffer_inc_ref` | `import MPP buffer` 共 **7009** 条；`finish frame ts=...` 共 **7009** 条 |
| 上游发 EOS（文件读完） | `gst_mpp_dec_finish`（gstmppdec.c:338）→ `reset(drain=TRUE)` → `stop_task` → `shutdown`（gstmppvideodec.c:276） | 送一个空的 EOS 包：`mpp_packet_set_eos`（290）+ `decode_put_packet` | `2.713 s finishing`，`stopping decoding thread` |
| 取帧线程取到带 EOS 标志的帧 | `gst_mpp_dec_loop`，gstmppdec.c:980～997 | `mpp_frame_get_eos` | `2.719 s got eos`，`leaving output thread: eos` |
| pipeline 切回 NULL | `gst_mpp_dec_stop`（gstmppdec.c:290） | `mpi->reset`（235）、`mpp_destroy`（314） | `2.720 s stopping` / `stopped` |

> **板上插件和这份源码不是同一次编译的**：板子 `gst-inspect-1.0 rockchipmpp` 显示 Version 1.14.4，SDK 源码的 meson.build 也是 1.14.4，但日志里的行号对不上（例如 `finish frame` 在板上日志里是 gstmppdec.c:913，源码里是 973 行）。说明是同一个版本号下的不同提交。**看日志时按函数名找，不要按行号找**。

## 3. 两个线程：一个送码流，一个取图像

日志第 3 列是线程地址，gst01 里一共出现 3 个：

| 线程地址 | 是谁 | 日志里干的事 |
|---|---|---|
| `0x55904eb0b0` | 我们的主线程（`gst_element_set_state` 在这里调） | `start`、`stop` |
| `0x7f94000b70` | 上游 qtdemux 的 streaming 线程，它 push 数据时顺着调到 mppvideodec | `set_format`、`handle_frame` × 7009、`finish` |
| `0x7f94000d10` | mppvideodec 自己开的取帧线程（pad task） | `loop` → `decode_get_frame`、`finish frame` × 7009、`got eos` |

```
qtdemux 的线程                                 mppvideodec 的取帧线程（gst_pad_start_task 开的）
───────────────                                ─────────────────────────────────────────
handle_frame(帧 N)                              loop()  ← GStreamer 反复调用，直到 pause
  mpp_packet_init(包, 码流地址, 大小)              decode_get_frame(超时 200 ms)
  decode_put_packet ──── MPP 内部队列 ────▶         ├─ info change → INFO_CHANGE_READY
  （放不进去就每 2 ms 重试，最多 2 s）                ├─ 正常帧 → 包成 GstBuffer → finish_frame → 推给 fakesink
  return                                          └─ EOS 帧 → pause 自己
```

- **为什么要两个线程**：MPP 是异步的，送进一个包不一定马上出一帧（H.264 有 B 帧重排、有参考帧缓存）。一个线程只管送，另一个只管取，谁也不用等谁。和 MPP 自带的 `mpi_dec_mt_test` 是同一个思路
- **开线程的地方**：gstmppdec.c:1053 `gst_pad_start_task(decoder->srcpad, gst_mpp_dec_loop, ...)`。pad task 是 GStreamer 给元素开线程的标准办法：它会**反复调用** `gst_mpp_dec_loop`，所以 loop 函数里没有 `while`，每次只处理一帧就返回
- **停线程的地方**：gstmppdec.c:997 `gst_pad_pause_task`（取到 EOS 或出错时自己暂停），gstmppdec.c:214 `gst_pad_stop_task`（真正停掉）
- **两个超时**：取帧 `MPP_OUTPUT_TIMEOUT_MS = 200`（gstmppdec.c:41），超时就返回 NULL，loop 直接 return，下一轮再取；送包 `MPP_INPUT_TIMEOUT_MS = 2000`（gstmppdec.c:42），送不进去超过 2 秒就报 `failed to send packet`

## 4. 送码流：handle_frame

gstmppdec.c:1018～1133，按顺序：

| 第几步 | 行号 | 干了什么 | 为什么 |
|---|---|---|---|
| 1 | 1036～1045 | 第一帧时 `gst_mpp_allocator_new()` 建一个分配器，取出它里面的 MPP buffer group，用 `MPP_DEC_SET_EXT_BUF_GROUP` 交给解码器 | 让 MPP 从这个 group 分配图像内存，后面才能零拷贝交给下游（见第 6 节） |
| 2 | 1047～1054 | 第一帧时调 `klass->startup`，再开取帧线程 | startup 里送 codec_data，见下面 |
| 3 | 1058～1059 | `gst_buffer_map` 拿到码流地址，`get_mpp_packet` 里 `mpp_packet_init(&mpkt, data, size)`（gstmppvideodec.c:232） | `mpp_packet_init` **不复制数据**，包里存的就是 GstBuffer 的地址；所以送完之前不能 unmap |
| 4 | 1064 | `mpp_packet_set_pts` | 让 MPP 把时间戳带到输出帧上 |
| 5 | 1069～1081 | 循环调 `send_mpp_packet`，最多 2 秒 | MPP 内部队列满时 `decode_put_packet` 返回非 0，要等取帧线程取走几帧再送 |
| 6 | 1084～1093 | 送成功后 unmap，把输入 buffer 换成一个空 buffer（只保留时间戳和标志） | 码流已经交给 MPP 了，没必要再占着内存 |

**codec_data 是什么**：板上日志里 caps 是 `stream-format=avc`，带一个 `codec_data=(buffer)014d401e...`。mp4 里的 H.264 不是 `00 00 00 01` 开头的 Annex B 格式，SPS/PPS 不在码流里，而是单独放在 mp4 头的 avcC 里，qtdemux 把它放进 caps 的 `codec_data` 字段。`gst_mpp_video_dec_startup`（gstmppvideodec.c:193）在第一帧前把它用 `mpp_packet_set_extra_data` 标记后送进 MPP（206～209），MPP 就知道这是 avcC 头，从里面取 SPS/PPS。

Day 2 读的是裸 `.h264` 文件（Annex B），SPS/PPS 就在码流里，所以没有这一步。sink pad 的 caps（gstmppvideodec.c:66）只要求 `parsed=true, alignment=au`，没有限制 `stream-format`，所以 h264parse 不用转格式，avc 直接送进来了。

**`alignment=au` 是什么**：au = access unit，一个 buffer 正好是一帧的码流。h264parse 保证这一点，所以 handle_frame 一次送一个完整的帧，不用像 Day 2 那样处理"一次没送完、指针往后挪"（`mpi_dec_light.cpp:154`）。gstmppdec.c:1158 的 `gst_video_decoder_set_packetized(decoder, TRUE)` 也是在告诉基类：输入已经按帧切好了。

## 5. 取图像：loop

gstmppdec.c:908～1015，每次调用处理一帧：

| 第几步 | 行号 | 干了什么 |
|---|---|---|
| 1 | 917～922 | `poll_mpp_frame(200 ms)`：设 `MPP_SET_OUTPUT_TIMEOUT`（只在超时值变化时设一次，gstmppvideodec.c:265～268），再 `decode_get_frame`。取不到（超时）就直接返回 |
| 2 | 926～930 | 是 info change 帧：`MPP_DEC_SET_INFO_CHANGE_READY` 通知 MPP 继续，`gst_mpp_dec_apply_info_change` 读宽高和 stride，设置输出 caps（NV12 640x480）。这一帧不输出 |
| 3 | 932～934 | `gst_mpp_dec_get_frame`：在基类排队等输出的 `GstVideoCodecFrame` 里，按 PTS 找出和这一帧对应的那个（线外，不展开） |
| 4 | 939～943 | 没有 buffer，或者 MPP 标了 discard / errinfo，就丢掉这一帧 |
| 5 | 952 | `gst_mpp_dec_get_gst_buffer`：把 MPP 帧包成 GstBuffer（零拷贝，见第 6 节） |
| 6 | 957 | `gst_buffer_resize(buffer, 0, GST_VIDEO_INFO_SIZE)`：MPP 的 buffer 比一帧大（有对齐、页对齐），截成正好一帧 |
| 7 | 976 | `gst_video_decoder_finish_frame`：交给基类，基类推给下游 |
| 8 | 980～998 | 帧上有 EOS 标志就设 `task_ret = GST_FLOW_EOS`，然后 `gst_pad_pause_task` 停掉自己 |

**info change 和 Day 2 的区别**：Day 2 在 info change 时才按 `buf_size` 建 buffer group、`MPP_DEC_SET_EXT_BUF_GROUP`，然后 `INFO_CHANGE_READY`（`mpi_dec_light.cpp:238～249`）。gstreamer 插件在**第一帧送进去之前**就把 group 交给了 MPP（第 4 节第 1 步），所以 info change 时只需要 `INFO_CHANGE_READY`，不用再建 group。group 是 internal 类型的（gstmppallocator.c:288 `mpp_buffer_group_get_internal`），MPP 需要多少就自己从里面分配多少。对照《MPP 开发参考》3.3.2，这属于"模式二：半内部分配模式"——用户建 group 交给解码器，内存由 MPP 按需分配。Day 2 默认也是这个模式，区别只在建 group 的时间。

**板上实测对上了**：`applying NV12 640x480 (640x480)` 括号里是 hor_stride × ver_stride，640 没有多出对齐，所以 gst03 用 `GstVideoFrame` 读到的 stride 也是 640；gst02 打印的每帧大小 460800 = 640 × 480 × 1.5，就是第 6 步 resize 后的大小。

## 6. 零拷贝：MPP 帧怎么变成 GstBuffer

`gst_mpp_dec_get_gst_buffer`（gstmppdec.c:776）→ `gst_mpp_allocator_import_mppbuf`（gstmppallocator.c:154）：

```
MppFrame
  └─ mpp_frame_get_buffer()          → MppBuffer（MPP 的一块 DRM 内存）
       └─ mpp_buffer_get_fd()         → dma-buf fd（gstmppallocator.c:164）
            └─ dup(fd)                → 复制一个新 fd，指向同一块物理内存（178）
                 └─ gst_fd_allocator_alloc()  → GstMemory（dma-buf 类型）（178）
                      └─ 放进 gst_buffer_new() 建的 GstBuffer（gstmppdec.c:805、837）
                           └─ gst_buffer_add_video_meta_full()：写上 stride、各平面偏移（839）
```

- **没有拷贝像素**：GstMemory 里存的是 fd，不是像素数据。下游要读像素时 mmap 这个 fd（gst03 里 `gst_video_frame_map` 就是这么读的）；下游如果也支持 dma-buf（例如 kmssink、RGA），直接把 fd 传过去，CPU 一个字节都不碰。gst02 打印的"dma-buf：是"就是这里来的
- **为什么要 `dup(fd)`**：`dup` 是 Linux 系统调用，复制一个文件描述符，新旧两个 fd 指向同一个内核对象（这里是同一块 dma-buf 内存）。GstMemory 释放时会 close 自己的 fd，如果不复制，就把 MPP 还在用的 fd 关掉了。各关各的，互不影响
- **内存什么时候还给 MPP**：`mpp_buffer_inc_ref(mbuf)`（183）先给 MppBuffer 引用计数加 1，再用 `gst_mini_object_set_qdata` 把 mbuf 挂在 GstMemory 上，并登记释放函数 `gst_mpp_mem_destroy`（184）。下游用完、GstMemory 被释放时，GStreamer 调 `gst_mpp_mem_destroy` → `mpp_buffer_put`（124），引用计数减 1，MPP 才能把这块内存拿去解下一帧。这就是 `gst_ptr.h` 里 `GstSampleUnrefDeleter` 注释说的"释放 sample 时，buffer 背后的 MPP 帧才还给解码器"
- **推论**：appsink 如果攒着 sample 不释放，MPP 的 buffer 会被占光，解码就卡住。gst03 设 `max-buffers=4`，就是限制 appsink 最多攒 4 帧

需要转格式或旋转时（`self->convert`，比如设了 `format=RGBA` 或 `rotation=90`），gstmppdec.c:844～853 会再调 `gst_mpp_dec_rga_convert` 用 RGA 转一次。这时就有一次硬件拷贝了。gst01 没设，`convert` 是 FALSE，直接在 845 行返回。

## 7. 结束：EOS 怎么进 MPP、又怎么出来

板上日志 2.713 s～2.722 s 这一段：

```
qtdemux 线程   finishing                       gst_mpp_dec_finish（gstmppdec.c:338）
               → reset(drain=TRUE)            gstmppdec.c:219
               → stopping decoding thread     gst_mpp_dec_stop_task（193）
               → klass->shutdown(drain=TRUE)  gstmppvideodec.c:276：
                    mpp_packet_init(&mpkt, NULL, 0)   空包
                    mpp_packet_set_eos(mpkt)          打上 EOS 标志
                    decode_put_packet                 送进去，失败就每 1 ms 重试
               → 等取帧线程自己停下（gstmppdec.c:205～211）

取帧线程       把 MPP 里剩下的帧取完、推完
               got eos                        取到带 EOS 标志的帧（gstmppdec.c:980～982）
               leaving output thread: eos     gst_pad_pause_task（997）

fakesink       收到 EOS → pipeline 的 bus 上发 EOS 消息 → 我们的 waitForEndOfStreamOrError 返回

主线程         stopping / stopped              切 NULL：gst_mpp_dec_stop → mpp_destroy（314）
```

和 Day 2 一样：文件读完后送一个带 EOS 标志的包（Day 2 在 `mpi_dec_light.cpp:163`），然后一直取帧，直到取到带 EOS 标志的帧才算解完。只是插件把"送"和"取"分在了两个线程。

`drain=FALSE` 的情况（seek、flush）不送 EOS 包，直接 `mpi->reset`（gstmppvideodec.c:282～285），丢掉 MPP 里还没解完的帧。

## 8. 和 Day 2 `mpi_dec_light.cpp` 对比

| | Day 2 自己写 | mppvideodec 插件 |
|---|---|---|
| 输入 | 裸 `.h264` 文件（Annex B），按固定大小读，一次可能送不完 | h264parse 切好的一帧（`alignment=au`），一次送完 |
| SPS/PPS | 在码流里 | mp4 的 avcC，作为 codec_data 用 `mpp_packet_set_extra_data` 先送 |
| 线程 | 一个线程，送一个包、取几帧，交替进行 | 两个线程：上游线程送，pad task 取 |
| buffer group | info change 时按 `buf_size` 建，`EXT_BUF_GROUP`，再 `INFO_CHANGE_READY` | 第一帧前就建好交给 MPP；info change 时只调 `INFO_CHANGE_READY` |
| 内存类型 | ION（默认 `MPP_DEC_BUF_HALF_INT`，`mpi_dec_utils.c:610～613`） | DRM（gstmppallocator.c:288） |
| 输出 | `fwrite` 到 `.yuv` 文件（CPU 读像素） | dma-buf fd 包成 GstMemory 推给下游（不碰像素） |
| 帧什么时候还给 MPP | 写完文件马上 `mpp_frame_deinit` | 下游释放 GstBuffer 时，`gst_mpp_mem_destroy` → `mpp_buffer_put` |
| EOS | 送带 EOS 的包，取到带 EOS 的帧就退出循环 | 一样，只是放在 `shutdown` 和 `loop` 两处 |

## 9. 元素属性对应哪里

`gst-inspect-1.0 mppvideodec` 能看到的属性，和源码的对应关系：

| 属性 | 默认 | 源码 | 作用 |
|---|---|---|---|
| `fast-mode` | TRUE | gstmppdec.c:373 | `MPP_DEC_SET_PARSER_FAST_MODE`，必须在 `mpp_init` 之前设（源码注释 372 行） |
| `ignore-error` | TRUE | gstmppdec.c:383 | `MPP_DEC_SET_DISABLE_ERROR`：码流有错也继续输出，不丢帧 |
| `format` | auto | gstmppvideodec.c 的 `PROP_FORMAT` | 和 MPP 输出不同时，`convert=TRUE`，用 RGA 转 |
| `rotation`、`width`、`height` | 0 | gstmppdec.c:1207～1223 | 同上，走 RGA；只有板上有 RGA 时才有这几个属性 |
| `crop-rectangle` | 无 | gstmppdec.c:811～835 | 不改像素，只在 GstBuffer 上加 `GstVideoCropMeta`，告诉下游显示哪一块 |
| `dma-feature` | FALSE | gstmppdec.c:419～429 | 输出 caps 上加 `memory:DMABuf`，下游明确知道是 dma-buf |

环境变量 `GST_MPP_DEC_DEFAULT_IGNORE_ERROR=0`、`GST_MPP_DEC_DEFAULT_FAST_MODE=0`、`GST_MPP_DEC_DMA_FEATURE=1` 可以改这几个默认值（gstmppdec.c:1236～1256）。

## 学完能回答

1. gst01 里 `mppvideodec` 从创建到销毁，按顺序调了哪些 MPP 接口？（`mpp_create` → `PARSER_FAST_MODE` → `mpp_init` → `DISABLE_ERROR` → `EXT_BUF_GROUP` → 送 codec_data → `decode_put_packet` / `decode_get_frame` 循环，中间一次 `INFO_CHANGE_READY` → EOS 包 → `reset` → `mpp_destroy`）
2. 送码流和取图像在哪两个线程？日志里怎么区分？（第 3 列线程地址）
3. gst02 为什么能看到"dma-buf：是"？（`dup(fd)` 包成 GstFdMemory，没有拷贝像素）
4. appsink 攒着 sample 不放，为什么解码会卡住？（MppBuffer 的引用计数一直没减，MPP 没有空闲 buffer 可用）
5. mp4 里的 H.264 没有 SPS/PPS，MPP 怎么知道宽高？（codec_data 作为 extra data 先送）
