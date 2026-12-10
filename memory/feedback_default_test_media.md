---
name: feedback-default-test-media
description: 2026-12-10 用户定：上板测试视频用板子上 /data/av/jar/ 里的 jar_1～4.mp4（1080p60 H.264 + AAC）；之前（2026-11-23 起）默认是 /userdata/day8_media/yequ_640x480.mp4
metadata:
  type: feedback
---

上板测试播放器、解码时，测试视频用板子上 `/data/av/jar/` 里的文件（2026-12-10 用户定）：

| 文件 | 大小 | 时长 | 视频帧数 |
|---|---|---|---|
| jar_1.mp4 | 338 MB | 831.8 秒 | 49854 |
| jar_2.mp4 | 239 MB | 739.4 秒 | 44319 |
| jar_3.mp4 | 283 MB | 812.0 秒 | 48666 |
| jar_4.mp4 | 288 MB | 824.5 秒 | 49417 |

4 个格式一样（2026-12-10 板上 ffprobe）：H.264 High 1920×1080 yuv420p 60000/1001 fps + AAC LC 44100 Hz 双声道。默认先用 jar_1.mp4。

**Why:** 2026-12-10 Day 6 上板验证时，用户说"视频在板子的 /data/av/jar 位置"，并要求写进记忆："测试视频用：/data/av/jar"。

**How to apply:**
- 运行脚本、程序里的默认片源（如 `kDefaultMediaPath`、`DEFAULT_MEDIA_PATH`）新写或要改时，用 /data/av/jar/jar_1.mp4；已提交的旧脚本不主动改，改之前先问
- 1080p 的 NV12 每帧 3 MB，m1 解 300 帧就是 933 MB，比 md5 时注意空间（/userdata 有 95 GB）
- 只有要测音画同步（需要 1000 Hz"滴"声对齐）时才换 sync_test_1080p.mp4，换之前说明原因
- 片源有声音，出声规则照 [[feedback-ask-before-sound]]：先静音，要听先问
- 以前的默认片源 /userdata/day8_media/yequ_640x480.mp4（12 MB，640x480）还在，day9 的 run_on_board_with_mac.sh 默认用的还是它
- 板子上其他 mp4：/oem/SampleVideo_1280x720_5mb.mp4、/opt/ui/src/apps/resource/media/movies/梵天神器片段1080p.mp4
