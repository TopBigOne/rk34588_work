---
name: project-na-audio
description: 2026-12-05 新增 NA 音频阶段（第 3～5 周，占原 N1 的位置），计划已写进周计划和 README；板子 ES8388 麦克风实测有信号；参考代码还没写
metadata:
  type: project
---

2026-12-05 用户指出一年计划只有视频、没有音频，做 NVR/IPC 会有短板，要求"插入一个短阶段，音频技术点不能缺失"。

- 阶段：NA `na_audio`，3 周，第 03～05 周（2026-12-07 ～ 12-27）。N1、N2 本来在 2026-11-20 就定了跳过，NA 放进它们空出来的位置，后面的周次不顺延；第 06～09 周空着。
- 里程碑：M1 ALSA 采集和 PCM、M2 重采样和手写 G.711、M3 AAC 和手写 ADTS、M4 Opus 和三种编码对比、M5 双轨 MP4、拍手测试、音频 SDP/RTCP SR 和封装对照表、M6 APM 降噪和回声消除。
- 改过的文件：`one_year_plan/第03～05周_NA_*.md`（新写）；第 03～09 周 N1/N2 的周计划状态改成 ⏭；第 10、28、29、31、37、39、41、42 周"不学音频"改成指向 NA；第 49 周题库加音频部分；`one_year_plan.md`、`3_one_year_work/README.md`（NA 一节）、`av_rd_training_plan.md`（A 线）、`JD分析.md`；`3_one_year_work/0_跨阶段接口.md` 第 7 节（`Mp4FileWriter::addAudioTrack` / `writeAudioPacket`）。都还**没提交**。
- 板子实测（2026-12-05）：采集用 card 3 `rockchip-es8388`（`hw:3,0`，dailink 名 ES8323）；录 2 秒峰值 825、RMS 73，两个声道一样（推断是单麦克风复制成双声道），还没对着说话确认过。sysroot 有 asound、swresample、avcodec（aac 编码器）、opus、opusenc、webrtc_audio_processing；板子上缺 libopusenc、libwebrtc_audio_processing，也没有 libfdk_aac。
- 工程目录 `3_one_year_work/NA_work/na_audio/`、分支 `one_year/na_audio`、前缀 `[oy_na_audio]`（计划里定的，还没建）。
- 下一步：写 NA 参考代码（claude_reference）；M6 的回声消除要放声音，先问用户。

相关：[[feedback-audio-not-missing]]、[[project-n0-status]]、[[feedback-ask-before-sound]]
