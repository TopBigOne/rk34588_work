---
name: reference-board-screenshot
description: 板子屏幕截图方法：kmsgrab --crtc 137 抓原始 BGRA，adb pull 后 ffmpeg 转 PNG，Claude 自己看上屏结果
metadata:
  type: reference
---

2026-12-09 用户说“你自己可以用 adb 截屏看结果”，上屏验收不必全靠问用户。

**能用的办法（2026-12-09 实测，截到了桌面）**：
```sh
adb shell "timeout 5 kmsgrab --crtc 137 > /tmp/screen.raw" < /dev/null   # 1080x1920 竖屏，stride 4352 字节，BGRA
adb pull /tmp/screen.raw $SCRATCHPAD/screen.raw
/usr/local/ffmpeg/4.4/bin/ffmpeg -v error -y -f rawvideo -pixel_format bgra -video_size 1088x1920 \
    -i $SCRATCHPAD/screen.raw -vf "crop=1080:1920:0:0,scale=540:960" -frames:v 1 $SCRATCHPAD/screen.png
```
然后用 Read 看 PNG。`kmsgrab` 在 /usr/bin（32 位静态程序），`--crtc` 的编号看 `kmsgrab` 不带参数时打印的 “Valid crtcs”。

**不能用的**：`weston-screenshooter` 报 `Output capture error: unauthorized`（weston 启动时没带 `--debug`）。

**没验证过**：播放视频时 waylandsink 可能把视频放在 overlay plane 上，`--crtc` 抓的可能只有 primary plane，截不到视频画面（推断）。第一次截视频时先确认；不行就试 `--plane`。

截图时机：在 `run_m4_on_board_with_mac.sh` 跑的同时另开一条 adb 命令截，比如程序启动后第 5 秒、第 11 秒（M5 的 ch3 卡顿期间）各截一张。相关：[[project-n0-status]]
