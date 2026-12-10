# 第 03 周（2026-12-07 ～ 12-13）：NA · M1 ALSA 采集和 PCM ＋ M2 重采样和手写 G.711

> **所属**：Q1 · [NA na_audio：音频采集、编码、封装和同步](../3_one_year_work/README.md#na-na_audio音频采集编码封装和同步3-周) ｜ [← 第 02 周](第02周_N0_M4和M5上板.md) ｜ [第 04 周 →](第04周_NA_M3M4_AAC和Opus.md) ｜ [概览](../one_year_plan.md)
> **投入**：主线约 15 小时，并行约 5 小时（20 小时是上限，不是指标）
> **细化程度**：详细
> **状态**：⬜
> **为什么有这一周**：2026-12-05 用户指出一年计划里只有视频，做 NVR/IPC 会有短板。NA 插在第 03～05 周（原来 N1 的位置，N1 在 2026-11-20 定了跳过），后面的周次不顺延。

## 本周目标

用板子上的麦克风录出一段 PCM，存成自己写头的 WAV，在 Mac 上能播；把 PCM 重采样成 8 kHz 单声道，再**自己写 G.711 A-law / μ-law 编解码**，结果和 FFmpeg 逐字节一致。

## 学完能回答的问题

1. 采样率、位深、声道各是什么？16 kHz、16 bit、单声道的 PCM，1 秒多少字节？一帧 20 ms 多少字节？
2. 声音从麦克风到你的程序走了哪几步？（麦克风 → ES8388 的 ADC → I2S → RK3588 → ALSA 驱动 → `snd_pcm_readi`）
3. ALSA 的 period 和 buffer 是什么关系？overrun（采集来不及读）时 `snd_pcm_readi` 返回什么，怎么恢复？
4. 交错（interleaved）和平面（planar）两种排布有什么区别？`S16` 和 `FLTP` 各是什么？
5. G.711 为什么是 8 kHz、8 bit、64 kbit/s？A-law 和 μ-law 的区别，国内安防用哪个？
6. 为什么 IPC 和 GB28181 喜欢用 G.711，而录像、直播用 AAC？

## 开始前要准备好

- 工程目录 `3_one_year_work/NA_work/na_audio/`，分支 `one_year/na_audio`，提交前缀 `[oy_na_audio]`。Claude 先写好架构文档、`m1流程.md`、`m2流程.md` 和 `claude_reference/` 里的参考实现。
- 板子的音频设备（2026-12-05 实测，`arecord -l`）：采集用 **card 3 `rockchip-es8388`，`hw:3,0`**（dailink 名字是 ES8323）；card 2 是 HDMI 输入，不用。
- 2026-12-05 用 `arecord -D hw:3,0 -f S16_LE -r 16000 -c 2 -d 2` 录了 2 秒：两个声道峰值都是 825、RMS 73，不是全 0 → 麦克风有信号（环境底噪）。两个声道数据一样，**推断**是一个麦克风复制成双声道。本周第 1 步对着麦克风说话再确认一次。
- **只录不放**：本周不往喇叭放声音，录出来的 WAV 拉回 Mac 听（见 `memory/feedback_ask_before_sound.md`）。

## 主线任务

> 代码由谁写：**ALSA 采集循环、WAV 头、G.711 编解码由你写**；CMake、日志、运行脚本直接复制。

| # | 任务 | 预计 | 做完得到什么 |
|:---:|---|:---:|---|
| 1 | **硬件链路**：`amixer -c 3 contents` 找出采集相关开关（`Main Mic`、`Capture Digital`、`Capture Mute`、`Left/Right PGA Mux`）；对着麦克风说话用 `arecord` 录 5 秒拉回 Mac 听；读 SDK 设备树里 ES8388 的 sound 节点，画出"麦克风 → ES8388 → I2S → RK3588"的图 | 2 h | 一张链路图；确认麦克风能录到人声 |
| 2 | **M1 ALSA 采集**：`snd_pcm_open`（`SND_PCM_STREAM_CAPTURE`）→ `snd_pcm_hw_params_*` 设格式 S16_LE、16 kHz、声道数、period（20 ms）、buffer（4 个 period）→ 循环 `snd_pcm_readi`；打印实际协商到的值（`hw` 设备不支持的参数会失败，`plughw` 会自动转换，两个都试一下） | 4 h | 能连续录 10 秒 |
| 3 | **WAV 头自己写**：44 字节（RIFF、fmt、data 三段），写完用 `ffprobe` 核对采样率、声道、时长 | 1 h | Mac 上能播的 `.wav` |
| 4 | **overrun 故障注入**：循环里故意 `sleep` 200 ms，看 `snd_pcm_readi` 返回 `-EPIPE`，用 `snd_pcm_prepare` 恢复，记下丢了多少样本 | 1.5 h | 一条问题案例：overrun 的现象和恢复 |
| 5 | **M2 重采样**：用 `libswresample` 把 16 kHz 双声道 S16 转成 8 kHz 单声道 S16，再转成 48 kHz FLTP（下周 AAC 要用）；对比转换前后的时长 | 2 h | 三份 PCM，时长都一致 |
| 6 | **M2 手写 G.711**：A-law 和 μ-law 的编码、解码（每种几十行）；8 kHz PCM → 编码 → 解码 → PCM；和 `ffmpeg -c:a pcm_alaw` / `pcm_mulaw` 的输出逐字节比较；算一下"原始 vs 编解码后"的信噪比 | 3 h | 和 FFmpeg 逐字节一致；码率 64 kbit/s |
| 7 | review + 填本周记录 | 1.5 h | — |

## 并行任务（E 原理和工具 / F 面试基本功）

| 线 | 任务 | 预计 |
|---|---|:---:|
| E | 用 Audacity（或 `ffmpeg -lavfi showspectrumpic`）看录到的 WAV 的波形和频谱；理解为什么 8 kHz 采样只能保留 4 kHz 以下的声音（奈奎斯特） | 2 h |
| F | Linux：阻塞读和非阻塞读的区别、`EINTR`、`EAGAIN`（和 ALSA 的 `-EPIPE`、`-EAGAIN` 对照着看） | 3 h |

## 资料

- ALSA 示例：alsa-lib 的 `test/pcm.c`；`arecord` 的源码 `alsa-utils/aplay/aplay.c`
- Day 8 播放器的 ALSA **播放**代码（反方向，可以对照）：`1_base_work/day8_qt_player/src/audio/`
- G.711：ITU-T G.711 标准（A-law 段落表）；FFmpeg `libavcodec/pcm_tablegen.h`（`linear2alaw`、`linear2ulaw`）
- swresample：FFmpeg 示例 `/usr/local/ffmpeg/4.4/share/ffmpeg/examples/resampling_audio.c`

## 验收

- [ ] 自己的程序在板子上录 10 秒、16 kHz 单声道，WAV 大小 = 44 + 10 × 16000 × 2 = 320044 字节，Mac 上能听到人声
- [ ] overrun 注入时程序不退出，能恢复，日志里写了丢了多少样本
- [ ] 手写 G.711 A-law、μ-law 的编码输出和 FFmpeg 逐字节一致
- [ ] 能口头讲清：1 秒 PCM 多少字节、period/buffer 的关系、为什么 G.711 是 64 kbit/s

## 本周不学

- ALSA 的插件配置（`asound.conf`、dmix、dsnoop）：用到再查。
- I2S 时序、ES8388 寄存器、写音频驱动：够用线是"知道 Codec 芯片做 ADC/DAC，和 SoC 之间走 I2S"。
- G.726、G.722 等其他电话语音编码：只认识名字（板子的 FFmpeg 都有编码器）。

## 本周记录（周末填）

- 实际用时：
- 碰到的问题（写进问题案例库）：
- 下周要调整的：
