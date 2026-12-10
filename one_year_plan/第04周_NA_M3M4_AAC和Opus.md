# 第 04 周（2026-12-14 ～ 12-20）：NA · M3 AAC 编码和 ADTS ＋ M4 Opus 和三种编码对比

> **所属**：Q1 · [NA na_audio：音频采集、编码、封装和同步](../3_one_year_work/README.md#na-na_audio音频采集编码封装和同步3-周) ｜ [← 第 03 周](第03周_NA_M1M2_采集PCM和G711.md) ｜ [第 05 周 →](第05周_NA_M5M6_音视频封装同步和对讲.md) ｜ [概览](../one_year_plan.md)
> **投入**：主线约 15 小时，并行约 5 小时（20 小时是上限，不是指标）
> **细化程度**：详细
> **状态**：⬜

## 本周目标

把麦克风采集的 PCM 实时编成 **AAC**（FFmpeg 自带的 aac 编码器），自己写 ADTS 头，存成 Mac 上能播的 `.aac`；再用 **libopus** 编成 Opus。最后用同一段录音比较 G.711、AAC、Opus 三种编码。

## 学完能回答的问题

1. AAC 一帧固定多少个样本？48 kHz 时一帧多少毫秒？Opus 一帧通常多长？为什么语音通话要用短帧？
2. ADTS 头和 AudioSpecificConfig（ASC）分别是什么？什么时候用 ADTS（`.aac` 文件、TS），什么时候用 ASC（MP4 的 esds、FLV 的 AAC sequence header、SDP 的 `config=`）？
3. 这和视频的 Annex-B（每帧带起始码）/ AVCC（参数集放 extradata）是不是一回事？
4. 为什么 FFmpeg 的 aac 编码器只收 `FLTP`？编码器的"前置填充"（priming / initial_padding）是什么，对音画同步有什么影响？
5. RK3588 有没有硬件音频编码器？音频为什么都用 CPU 软件编码，CPU 占用大概多少？
6. G.711、AAC、Opus 各适合什么场景？（安防平台、录像/直播、WebRTC 对讲）

## 开始前要准备好

- 第 03 周完成：能采集、能重采样。
- 库（2026-12-05 查过）：sysroot 里有 `libavcodec`（FFmpeg 4.4）、`libswresample`、`libopus`、`libopusenc`；板子的 FFmpeg 有 `aac`、`libopus`、`pcm_alaw`、`pcm_mulaw` 编码器，**没有 libfdk_aac**。板子 `/usr/lib` 里有 `libopus.so`，**没有 `libopusenc.so`**（要用时从 sysroot 推到 `/userdata`）。
- Claude 已写好 `m3流程.md`、`m4流程.md` 和参考实现。

## 主线任务

> 代码由谁写：**AAC 编码循环（送帧、取包、凑满 1024 个样本）、ADTS 头的写和解析、Opus 编码循环由你写**；对比脚本 Claude 写。

| # | 任务 | 预计 | 做完得到什么 |
|:---:|---|:---:|---|
| 1 | 读 FFmpeg 示例 `encode_audio.c`，画出 `avcodec_send_frame` → `avcodec_receive_packet` 的顺序；对照 Day 1 的 MPP 编码，看音频和视频的编码接口哪里一样 | 1.5 h | 一张调用顺序图 |
| 2 | **M3 AAC 编码**：48 kHz FLTP → aac 编码器（AAC-LC，64 kbit/s）；采集的 period 是 20 ms（960 个样本），编码器要 1024 个 → 自己写一个小的样本缓冲凑帧；结束时送空帧把编码器冲干净 | 4 h | 实时编码，不丢样本 |
| 3 | **ADTS 头自己写**（7 字节：同步字、profile、采样率索引、声道、帧长）；写成 `.aac`，Mac 上用 ffplay 播；再写一个 ADTS 解析器打印每帧的长度；从编码器的 `extradata` 拿 2 字节 ASC，和 ADTS 里的字段对照 | 3 h | `.aac` 能播；ADTS 和 ASC 能互相换算 |
| 4 | 用 `ffprobe -show_streams` 看 `initial_padding`（前置填充，**推断**是 1024 个样本，本周核对）；记下编码一帧的耗时和整体 CPU 占用 | 1 h | 实测数字 |
| 5 | **M4 Opus 编码**：libopus，48 kHz 单声道、20 ms 一帧、`OPUS_APPLICATION_VOIP`，码率 24 kbit/s；先存成裸帧并自己记长度，再用 libopusenc（或 FFmpeg）存成 `.opus` 在 Mac 上播 | 2.5 h | `.opus` 能播 |
| 6 | **三种编码对比**：同一段 10 秒录音（说话、安静各一半），分别用 G.711（第 03 周）、AAC、Opus 编码，比较码率、每帧时长、算法延迟、编码耗时；拉回 Mac 听，记下主观感受 | 2 h | 一张对比表 |
| 7 | review + 填本周记录 | 1 h | — |

## 并行任务

| 线 | 任务 | 预计 |
|---|---|:---:|
| E | 读 ADTS 头的位定义（ISO 14496-3 第 1.A.2 节），手算一个真实 `.aac` 文件头 7 个字节每一位的意思 | 2 h |
| F | C++：环形缓冲区（音频凑帧刚好用上），写一遍并写测试 | 3 h |

## 资料

- FFmpeg 示例：`/usr/local/ffmpeg/4.4/share/ffmpeg/examples/encode_audio.c`、`transcode_aac.c`（重采样 + 凑帧 + AAC，最接近本周）
- AAC：ISO/IEC 14496-3（ADTS 在 1.A.2，AudioSpecificConfig 在 1.6.2.1）
- Opus：RFC 6716（编码）、`opus/opus.h` 的注释；libopusenc 的 `opusenc.h`
- Day 8 播放器的 AAC **解码**（反方向）：`1_base_work/day8_qt_player/src/audio/`

## 验收

- [ ] 板子上实时采集并 AAC 编码 30 秒，`.aac` 在 Mac 上能播，`ffprobe` 显示 aac LC、48000 Hz、时长约 30 秒
- [ ] 自己的 ADTS 解析器打印出的帧数 = ffprobe 的帧数
- [ ] `.opus` 能播
- [ ] 三种编码的对比表（码率、帧长、编码耗时、主观音质）

## 本周不学

- AAC 的编码算法（MDCT、心理声学模型）、HE-AAC 的 SBR/PS：够用线是"知道 HE-AAC 适合低码率"。
- Opus 内部的 SILK/CELT 混合结构：够用线是"语音和音乐都能编、延迟低、WebRTC 必须支持"。
- MP3：老格式，安防和 WebRTC 都不用。

## 本周记录（周末填）

- 实际用时：
- 碰到的问题（写进问题案例库）：
- 下周要调整的：
