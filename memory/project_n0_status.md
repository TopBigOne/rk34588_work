---
name: project-n0-status
description: 一年计划 N0（n0_nvr_mosaic）和 N1～N14 的进度断点：N0 参考代码 M1～M3 已上板；N3、N10 参考代码写完未上板；N9 M1 平台 2026-11-30 在 Mac 起好，M2 待接网线上板；N4 参考代码 2026-11-29 写完并上板
metadata:
  type: project
---

## 目录和约定（2026-11-20 用户定）
- 一年计划的工程放 `3_one_year_work/NX_work/nX_xxx/`（N0～N14），周计划在 `one_year_plan/第XX周_*.md`。周计划、README 里写的 `2_nvr_work/nX_xxx/` 作废。
- 每个阶段工程下有 `claude_reference/`：Claude 的参考实现，**要提交**（2026-11-20 用户先说不提交，同日改成要提交；`.gitignore` 只忽略 `build/`、`build-*/`）。里面按周分子目录（名字 = 周计划文件名），每个周目录是能单独编译的完整快照。没有阶段的 12 周放 `99_other_work/claude_reference/`。
- 用户自己的代码写在工程根的 `src/`；用户 CLion 建的 `CMakeLists.txt`、`main.cpp`、`.clang-format` 不动。
- 分支 `one_year/n0_nvr_mosaic`（用户建，初始提交 ecea121；2026-12-03 从 `n0_nvr_mosaic` 改名，远程旧分支已删），提交前缀 `[oy_n0_nvr_mosaic]`；后面阶段 `[oy_nX_xxx]`。
- 用户 2026-11-20 说：参考代码**先只要代码**，注释和技术方案等学到那个阶段再补。

## N0 n0_nvr_mosaic
- 设计 `doc/0_设计.md`（用户已批准）、计划 `doc/1_计划.md`、执行记录 `.superpowers/sdd/1_计划/progress.md`（含 Ruling）。
- 方案 B：Day 6 全部重写，Day 8 只读；新增 M5：4 路不同帧率（30/15/60/30+第 300 帧停 2 秒）按主时钟对齐拼图（每格：到点帧取最新、旧的丢弃，没到点重复）。
- 参考代码：`claude_reference/第01周_N0_M1到M3上板/`（M1～M3，从 Day 6 复制）、`第02周_N0_M4和M5上板/`（+M4 FIFO+gst 上屏、`run_m4_on_board_with_mac.sh`；+M5 `sync/master_clock`、`FrameQueue::tryPopIfDue`、`setPtsFrameRate`、`setDecodeStall`、`composeAlignedMosaic`、`m5test` 自测、`make_m5_inputs.sh`）。两份都交叉编译 0 警告，**都没上板**（编译目录 `build`）。
- M5 输入已生成在 `/Users/dev/Documents/AV/rk_test_data/`：n0_ch1_15fps.h264 902 帧、n0_ch2_60fps.h264 3606 帧（`-vf fps` 会因裸码流时间戳乱生成几百 MB，改用 setpts 按帧号）；还没 adb push。
- 文档：`doc/m1流程.md`、`m2流程.md`（Day 6 底稿迁移，实测数字是 Day 6 的）、`m3流程.md`（247 行，未上板）、`m4流程.md`、`m5流程.md`（2026-11-20 写完，未上板，数字都标“推断”，第 6 节留了实测记录模板；m5 配图 `doc/img/m5/m5_clock_timeline.svg`，Chrome 渲染检查过）。用户还没看过 m4、m5 文档，也没提交。
- 第 01、02 周计划已改成 n0 路径；第 02 周加了 M5，删了 Day 8 上板（11-19 已通过）。
- 2026-12-09 加 M1～M5 时序图（`doc/img/arch/n0_m1～m5_sequence.svg`，按 src 画；生成脚本 `doc/img/arch/generate_n0_sequence_svgs.py`），m1流程.md 新增 2.8 节（类分工、里程碑用到谁、快照 / src 改名对照）。说明文字里的旧名字改成 src 的，完整代码一节仍是快照原文；其他没涉及改名的行号还是快照的，没统一核对。coding_style.md 加了 Chunk / Packet / Frame 命名规则。提交 338b397、23bfd30、aabe6fd，已 push 到 origin/master。

## 2026-11-26 上板实测（第 01 周参考代码，build 目录）
- 从 day9_mpp_ffplayer 切回 n0_nvr_mosaic 分支开始 N0 学习。板子 adb 序列号 3a6aff9a20ba7de4（ATK-DLRK3588）。
- M1：1803/1803/60/60，错误帧 0，总用时 2948 ms。M2：每路贴入 = 解出，1803 张大图，7277 ms，247.8 张/秒，队列最多 4 帧。
- **M3 上板通过**：1803 帧，15874 ms，113.6 fps，输出 29806407 字节；ffprobe hevc 1920x1080 1803 帧，ffmpeg 解码 0 报错；跑两次 md5 一致（884ce0a8b38532be4c2c8d22ff04d6a3，第二次 15791 ms）。m3流程.md 的“推断”数字可以换成这些。
- 用户 11-26 开始在工程根 `src/` 手敲 M1～M3。
- 2026-12-08：用户手敲的 M3（EncodeStage + m3_encode_mosaic）review 后改完并上板通过：1803 帧，114.6 fps，29806407 字节，两次 md5 一致 884ce0a8…，实测数字已补进 doc/m3流程.md 6.2 节；代码和文档都还没提交。下一步 M4。（之后已提交：c9442b4、386e2c6、948c29b）
- 2026-12-08：用户手敲的 M4 review 后提交并 push：代码 59357bb（函数按用户要求改名 `runM4EncodeMosaicToFifo`，注释写明上屏的是另一个进程 gst-launch-1.0；文件名仍是 m4_show_mosaic），脚本 6d80093（`run_m4_on_board_with_mac.sh`，编译目录改成 cmake-build-rk3588-debug）。交叉编译 0 警告，**未上板**。下一步：上板看屏幕、记播放秒数、`GST_SINK=waylandsinkxxx` 验证不卡死，实测填进 doc/m4流程.md 第 6 节、脚本第 10 行状态同步改。
- 2026-12-08～09：按 coding_style.md 6.1 大批改名（fillNv12Picture、paintNv12PictureToBlack、composeMosaicByClock、decode_channel.cpp、drawn/dropped/repeatedFrameCount 等），规范补了 3.12～3.17。用户手敲 M5 写完（MasterClock 和参考逐字一致、DecodeStage 打 pts、main 接 m5test/m5/m5screen），交叉编译 0 警告；新增 doc/pts时间戳计算.md；make_m5_inputs.sh 复制到工程根并跑过（两文件 md5 和板子一致：02bf6cf6…、4fdbbdedf…）。**2026-12-09 m5test 上板 12 条全过**。改名、M5 代码、文档都**未提交**。下一步：m5 → 回归 m2、m3 md5 → m5screen（用户看屏幕），M4 也还没上板。
- 2026-12-09 更新：M4 上板（用时 60048 ms，gst 按正常速度播，FIFO 背压拖成实时；屏幕画面待用户确认）；m5 上板 1804 张 60185 ms，数字和 m5流程.md 推算对上（已补进文档 1.1、1.2、6.2）；改名后回归 m2（两次 md5 3b22d207… 一致，6220800 字节）、m3（md5 884ce0a8… 和基线一致）通过。新建工程根 README.md（M1～M5 总表）。全部**未提交**。剩：m5screen 用户看屏幕、M4 屏幕确认。
- 2026-12-09 已提交并 push：代码 c9454b1（M5 + 全部改名）、脚本 23bb96a、文档 a6db34f（README.md、pts时间戳计算.md 等）。之后 m5流程.md 又加了 2.1 节（make_m5_inputs.sh 是干嘛的），**未提交**。m5screen 用户看屏幕确认“一切正常”（4 格同步、ch3 定住约 2 秒后跳回），M4 画面也正常；m5screen 日志 1804 张 60175 ms，计数和 m5 完全一样，字节数 30178710（M5 每次字节数略有不同，按实际时间取帧，推断）。这些还没填进 README、m5流程.md、m4流程.md 第 6 节（新会话第 1 阶段时一起填）。
- **2026-12-09 新任务（开新会话做）：给 `n0_nvr_mosaic/src/` 全部代码补注释 + 改模糊的名字**。用户已授权改名（“有的方法和函数命名比较模糊的，顺便改一下，做到见名知意”），改完在报告里列出改名清单即可，不用逐个再问。分 3 阶段，每阶段做完：交叉编译 0 警告 → 报告 → 用户决定下一阶段（**2026-12-09 用户说：只是写注释，不用上板运行**，原来计划里的上板回归取消）：
  1. 第 1、2 层：`common/`、`source/`、`decoder/`、`encoder/`、`rga/`、`sink/`（约 1100 行）
  2. 第 3 层：`pipeline/`（含 `encode/`）、`sync/`（约 860 行）
  3. 第 4 层：`app/`、`main.cpp`（约 900 行）
  规则：CLAUDE.md 的“注释”和“知识点逐行注释”（每个函数 Doxygen 四项写全，MPP/RGA/Linux/C++ 知识点逐行讲，先字面意思再作用，没核对的写“推断”）；命名按 `coding_style.md` 3.12～3.17（动词表、只说自己做的事、一词一义、来源同词、自查五条）和 6.2 遗留（`AlignedChannelInput`、`runAlignedMosaicPipeline`、`runM5AlignedMosaic`、`runM5AlignedMosaicOnScreen` 去掉 Aligned）。已知还要改的小名字：`DecodeChannel::setDecodeStatus(reqIsDecodeOk)`、`DecodeStage::open` 参数 `_logName`、`framePerSecond`→`fps`/`framesPerSecond`。改名后同步 coding_style.md 第 6 节、README.md、m5流程.md 里引用的名字；代码 / 文档分开提交。

- **2026-12-09 第 1 阶段（common/source/decoder/encoder/rga/sink）注释 + 改名写完**，交叉编译 0 警告，不上板（用户说写注释不用上板）。改名清单记在 coding_style.md 6.1.1，动词表加了 put/take。调用处只改了 decode_stage.cpp、encode_stage.cpp 的方法名（第 2 阶段的注释没动）。已提交：代码 53734b3，文档另一个提交。2026-12-09 同日第 2 阶段（pipeline/、sync/）也写完：交叉编译 0 警告，改名清单在 coding_style.md 6.1.2，pts时间戳计算.md 同步了新名字，m5流程.md 引用的是 claude_reference 的代码、只在第 7 行对照说明里补了改名；**未提交**。第 2 阶段已提交 d6bdfd7、ae11ba4。第 3 阶段（app/、main.cpp）同日写完：交叉编译 0 警告，改名在 coding_style.md 6.1.3（6.2 遗留的 Aligned 改完，6.2 节已删），main.cpp 默认参数注释、m4 快放推断已改准。3 个阶段全部写完并提交。同日 m4流程.md 补了 M4 实测（60048 ms 正常速度），快放推断改掉：查源码确认 MPP H.265 编码器总在 SPS 的 VUI 里写 timing info（h265e_ps.c:336、:384～386、:189～190），h265parse 按它补时间戳（推断）；已提交。

## 2026-12-03 用户手敲的 M1 上板通过（工程根 src/，cmake-build-rk3588-debug）
- 1803/1803/60/60，错误帧 0，读入字节 = 文件大小，总用时 3068 ms。**未提交**。
- review 时修过的坑：`mpp_init(&decoderCtx)` 多了 `&`（MppCtx 是 void*，编译不报错，运行 ret=-2）；readNextFrame 漏了交出好帧；getErrorFrameCount 返回错字段；漏 limit_config。
- 剩下的建议项（用户暂不改）：Doxygen 注释、mpp_decoder.h:25 的旧名 frameGroupPtr、多余 `<iostream>`、命名（`_logName`→`requestedLogName`、循环变量 `i`、`decodeStage`→`decodeStagePtr`）。

## N1～N14
- 14 份计划都在各自 `claude_reference/0_计划.md`。跨阶段接口以 `3_one_year_work/0_跨阶段接口.md` 为准（N2 的 EncodedFrame/StreamInfo/RtspReceiver，N3 的 Mp4FileWriter 等）。Claude 代做的决定和要买的硬件在 `3_one_year_work/0_计划汇总和待确认.md`，**用户还没过目**。
- 代码一行都没写（N2 有 6 个被打断的半成品文件）。写代码的通用约定在 `3_one_year_work/0_参考代码编写约定.md`（但用户已改成“只要代码、不要注释和文档”，用前先改这份）。

## token 教训（2026-11-20）
- 一晚上同时开 5 个计划子助手 + 7 个代码/文档子助手，每个约 20 万 token，撞了组织月度消费上限，全部中断。用户明确说太费。
- 以后：一次只开一个子助手、说明压短、先报估算再做；主会话上下文太长时换新会话。实测：一个写文档的子助手约 9.4 万 token，周额度约涨 1 个百分点。

## N3 n3_recorder
- 2026-11-20 第 10 周 M1 参考代码写完：交叉编译 0 警告、Mac 单测和 Mac 端到端通过（aaa.264 → 60 秒 MP4，1800 帧），未上板，RTSP 输入没跑（SRS 没编译）。第 11 周 M2 分段也写完（Mac 端到端：10 分钟 → 10 个 60.1 秒的文件，帧数合计 18000）。细节和接口在 `claude_reference/1_实现记录.md`。第 13 周 M3 SQLite 索引也写完（Mac：10 条记录、大小和首尾相接都对、查询走索引、Ctrl+C 补结束时间、kill -9 留 NULL）。第 14 周 M4 也写完，**N3 参考代码全部完成**（Mac：配额 200 MB 剩 3 段 166 MB；kill -9 只丢内存里那一个片段，靠 AVFMT_FLAG_FLUSH_PACKETS；启动修复后 NULL 为 0；故障注入测了目录被删、数据库损坏）。N3 全部没上板。下一个阶段按顺序是 N10。

## N10 n10_ai_event
- 2026-11-20 第 15 周 M0 参考代码写完：`RknnModel`（RAII）、`detection_types.h`、`m0` 单张图检测（CPU letterbox + SDK demo 原样复制的 postprocess）、`check_rknn_env_on_board.sh`、`tools/convert/convert_yolov5.sh`（rk-dev 上跑）。交叉编译 0 警告；未上板；转换脚本没跑（要在 rk-dev 装几 GB 依赖，等用户点头）。模型不进仓库，run 脚本从 SDK 直接 push。细节在 `N10_work/n10_ai_event/claude_reference/1_实现记录.md`。同日第 16 周 M1 也写完：RGA 前处理、自写 YOLOv5 后处理 + 按类别 NMS、DetectStage、`m1`（视频）和 `m1cmp`（和 demo 后处理对比）；交叉编译 0 警告，Mac 单测 33 项全过（和 demo 对比最大误差 2 像素；发现 demo 的 NMS 会跨类别抑制）；未上板，缺有人的测试视频。同日第 17 周 M2 也写完：NV12 画框、预录缓冲、事件状态机、EventRecorder（N3 的 FfmpegFrameSource + Mp4FileWriter）、SQLite events 表、LatestSlot、`m2`；交叉编译 0 警告，Mac 单测 84 项全过（aaa.264 端到端：20～25 秒有人 → 25.4 秒事件文件，0 解码错误）；未上板。同日第 18 周 M3 也写完，**N10 参考代码全部完成**：YOLOv8 后处理（DFL，和 model_zoo process_i8 对比一致）、`RknnModel::duplicateFrom/setCoreMask`、`DetectWorkerPool`（多 context 多线程，结果按顺序回调）、`m3bench`/`m3models`/`m3cmp`/`m3fault`、`convert_yolov8.sh`（没跑）；交叉编译 0 警告，Mac 单测 106 项全过；未上板。YOLOv8 模型还没有：正点原子 zip 自带的是 toolkit 2.3.2 转的，和板子 runtime 2.0.0b0 推断不配。下一个阶段 N5。
- 注意：2026-11-20 `adb devices` 里的 R5CWA1RSV3T 是三星手机 SM-A5460，不是板子。

## N4 n4_playback
- 2026-11-29 用户让跳过顺序直接写 N4（N5～N12 还没写）。**N4 参考代码全部完成并上板**：第 39 周 M1 按时间定位 + M2 跨文件连续播放、第 40 周 M3 倍速 + M4 Qt 界面。两周都交叉编译 0 警告，Mac 单测 76 / 81 条全过。细节、实测数字、接口在 `N4_work/n4_playback/claude_reference/1_实现记录.md`。
- 上板结论：seek 差值 ≤ 31 ms，MPP 解出的帧和 ffmpeg 软解 md5 一致；2×/4× 送显稳定在 30 fps；8×/16× 只解 I 帧；IMMEDIATE_OUT 没区别；三种故障注入都不崩溃。
- 板子上的测试录像在 `/userdata/n4_test_rec`（`prepare_test_recordings.sh` 用 N3 的程序生成，顺带确认了板子有 libsqlite3）。
- 坑：工具链 glibc 头文件是 2.38，C++20 下 `strtoll`/`sscanf` 变成 `__isoc23_*`，板子跑不了 → 用 `std::from_chars`（后面阶段都要注意）。
- 等用户定：切段时卡一下约 170 ms（要不要提前打开下一段）；录屏要用户在板子前做。没提交。

## N6 n6_rate_control
- 2026-11-29 用户让写第 25、26、27 周的代码：**三周参考代码全部写完，都没上板**。交叉编译 0 警告；Mac 单测 50 / 53 / 71 项全过（x264 流程在 Mac 上用 h264_videotoolbox 跑通）。细节、和计划的偏差、上板命令在 `N6_work/n6_rate_control/claude_reference/1_实现记录.md`。
- 上板入口：`scripts/board_run_matrix.sh m0|m1|m2|m3|m4qp|m4sg|m5|fault` → `pull_results.sh` → `mac_report.py`。PSNR 默认在板子上算（QUALITY_ON=mac 可切）。
- 坑：shell 里 `"$变量："`（变量后紧跟全角标点）会被当成变量名的一部分，`set -u` 下直接退出 → 一律写 `${变量}`；psnr 比裸 .h264 前要 `setpts=N/(fps*TB)`，否则帧配错。
- 码控实验报告要等上板数据。没提交。

## N12 n12_webrtc
- 2026-11-29 三周参考代码都写完（未提交）。libdatachannel v0.24.9：源码 `/Users/dev/Documents/AV/third_lib/libdatachannel`；板子版装在 `/Users/dev/rk-toolchain/libdatachannel-rk3588`（要 `-include glibc237_compat.h`），已推到板子 `/userdata/libdatachannel/lib`；Mac 版在源码下的 `install-mac`（Mac 自测用）。用户问过要不要用本地的 Google libwebrtc（`/Users/dev/Documents/AV/webRtc`，m140，只拉了 mac/android 依赖）：流量和工作量太大，只当阅读材料。文档 `N12_work/n12_webrtc/doc/交叉编译libdatachannel和libwebrtc.md`。
- 交叉编译 0 警告；Mac `test_on_mac.sh` 全过（含 SRS 转 RTMP/RTSP、丢 5% 包后 NACK 全部补回）；板子回环（发送端和接收端都在板子上）测过 m1/m2/m3：PLI → IDR 约 45 ms。细节在 `claude_reference/1_实现记录.md`。
- 板子**没有网线**（只有 lo），还没和 Chrome 连过；Chrome 接不接受 `profile-level-id=640028` 也没验证。
- 板子的坑：adbd 不支持 `adb reverse`（error: closed）；板子 FFmpeg 的 RTMP 是 librtmp，不支持 `-listen`；摄像头已装回（/dev/video22）。

## N13 n13_camera_pipeline
- 2026-11-29 第 35 周参考工程写完并**全部上板跑过**（未提交）：链路表、按名字找节点（CIF model 名 ↔ ISP 图里的同名输入实体）、chip ID 0xE0、SHR0 + exposure = VTS 2250、3A 对照（停 3A 后 Y 103→29.5、发绿，sensor 曝光没变）、故障注入。细节在 `N13_work/n13_camera_pipeline/claude_reference/1_实现记录.md`。
- 实测和计划不一样：mainpath 要 4096x3000 会真给（拉伸放大），不会改回去；3A 停掉、又不在采集时，I2C 读 sensor 报 ENXIO。

## N14 n14_android_ipc
- 2026-11-29 三周 Android 工程写完（未提交）：Camera2 → MediaCodec（Surface 输入）→ EncodedFrameFanOut → .h264 / RootEncoder RTMP / MediaMuxer MP4；Mp4Player（MediaExtractor + seek）。AGP 9.1.1 + Gradle 9.3.1（缓存里的 gradle 直接跑），0 警告。
- **手机没连上，真机部分全没跑**；Mac 上 JVM 单测里 RtmpPushSink 真推到 SRS（600 帧），ffmpeg 拉 RTMP / RTSP 解码 0 报错。手机脚本：`scripts/record_on_phone.sh`、`push_on_phone.sh`、`mp4_on_phone.sh`（am start --es autoAction 自动跑），要 PHONE_SERIAL。细节在 `N14_work/n14_android_ipc/claude_reference/1_实现记录.md`。

## N8 n8_onvif
- 2026-11-29 第 38 周写完（未提交）。没有真 IPC、没网线 → 自写假 IPC `tools/fake_onvif_device`（组播 / 单播 Probe + 4 个 SOAP + 真校验 WS-Security）。Mac 单测 48 条、`test_on_mac.sh`（SRS + 拉流 + 4 种故障）全过；板上回环（定向 Probe 127.0.0.1）通过。
- 板子**没有 libcurl.so**，HTTP POST 手写；拉流用 libavformat。用户 2026-11-29 选了不做 N9（WVP 镜像要下载 GB 级，Mac 在用手机热点），问过 N1 的情况（仍是 11-20 定的跳过状态，用户没说要不要做）。细节在 `N8_work/n8_onvif/claude_reference/1_实现记录.md`。

## 下一步
1. 用户看 m4、m5 文档；要提交时 md 一批、memory 一批。问题案例库文件还不存在，m4（上屏快放）、m5（实测和推断的差距）的候选条目上板后再写。
2. N1～N14 代码：只写代码 + 交叉编译通过，一次一个阶段。**2026-11-20 用户定跳过 N1、N2**（见 [[feedback-rtsp-use-only]]），从 N3 开始：N3 → N10 → N5 → N6 → N11 → N7 → N12 → N4 → N9 → N8 → N13 → N14；估计共 120 万～200 万 token。已完成 N3、N10、N4（2026-11-29 提前做的）、N6（2026-11-29）、N12（2026-11-29）、N13（2026-11-29，已上板）、N14（2026-11-29，没上手机）、N8（2026-11-29，假 IPC 验证）。
3. 板子回来后：按 `doc/1_计划.md` 的 Task 1、2、5～8 上板验证（m1～m5、m5test）。

相关：[[project-day6-status]]、[[feedback-architecture-first]]

## N9 n9_gb28181
- 2026-11-29 第 36 周（M2 注册 + 心跳）、第 37 周（M3 Catalog + INVITE + PS + RTP）参考代码都写完：交叉编译 0 警告，Mac 测试 66 / 127 条全过（假平台 `tests/fake_gb_platform.h` 在本机 UDP 上跑完整信令和推流）。**没上板**（要网线），M1（docker 起 WVP + ZLM）也没做。细节在 `claude_reference/1_实现记录.md`。
- 码流源用 N7 的 FileAccessUnitSource（摄像头已拆），不链 MPP，Mac 上也能跑。代码已提交（b6f695b 等）。
- 2026-11-30 M1 在 Mac 上做完：WVP 仓库 `/Users/dev/Documents/AV/third_lib/wvp-GB28181-pro/docker` 用 build.sh 本地构建（要 JDK 21 = JBR 21，brew 装了 Maven），`docker compose up -d` 起 WVP + ZLM；改 WVP 的 `.env` 去对齐板子 app_config.h（3402… / 12345678，IP 10.20.8.100）。参数记在 `第36周…/platform/平台参数.md`（d9afc16），app_config.h 注释同步（7b2f2b0），已 push。下一步：网页"国标设置"核对、板子接网线 ping Mac、M2 上板注册。
