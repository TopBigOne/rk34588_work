#!/bin/sh
# 在板子上用板子自带的 ffmpeg（/usr/bin/ffmpeg，带 libx264）把 aaa.264 转成 N7 用的测试码流：
#   GOP 30（每秒一个 IDR，HLS 才能切 1 秒分片）、不要 B 帧（PTS = DTS）、Baseline、4 Mbit/s、30 fps
# Mac 上的 FFmpeg 4.4 只有 h264_videotoolbox：-bf 0 不起作用（实测还是有 B 帧），baseline 直接报错，所以放到板子上转。
# 2026-11-29 实测：用时 27 秒，1803 帧，61 个 IDR，间隔都是 30 帧，30 MB
ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
$ADB shell 'cd /userdata/av && [ -f aaa.264 ] || { echo "板子上没有 /userdata/av/aaa.264，先从 Mac 推上去：adb push /Users/dev/Documents/AV/rk_test_data/aaa.264 /userdata/av/"; exit 1; }
ffmpeg -y -v error -r 30 -i aaa.264 -c:v libx264 -preset veryfast -profile:v baseline \
    -g 30 -keyint_min 30 -sc_threshold 0 -bf 0 -b:v 4M -maxrate 4M -bufsize 4M -an -f h264 n7_gop30_1080p.h264 &&
ls -l n7_gop30_1080p.h264' < /dev/null
