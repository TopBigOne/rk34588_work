#!/bin/sh
# BufferTest 的启动脚本：放在板子上，正点原子桌面 systemui 点 BufferTest 图标时执行它
# （/opt/ui/src/apps/buffertest 是指向本文件的软链接，由 install_app_on_board_with_mac.sh 建立）
# 不带参数时播 DEFAULT_MEDIA_PATH；内存配置默认半内部，播放时点右边的「内存配置」按钮换
APP_DIR=/userdata/apps/buffertest
LOG_FILE=$APP_DIR/buffertest.log           # 放在 /userdata：板子重启后还在（/tmp 会清空）
DEFAULT_MEDIA_PATH=/data/av/jar/jar_1.mp4  # 测试视频（2026-12-10 用户定：/data/av/jar）

# /etc/profile：systemui 启动程序时环境变量很少，先读一遍系统的默认设置
. /etc/profile

# 连上板子桌面（weston）要的环境变量：Wayland socket 在 /var/run/wayland-0
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/var/run}
export WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-wayland-0}
export QT_QPA_PLATFORM=wayland
# 程序看到 SYSTEMUI_APP_NAME 才去请 systemui 把桌面藏起来，名字要和 apk2.cfg 第 3 列一样
export SYSTEMUI_APP_NAME=buffertest
# 优先用自己编译的新版 MPP（程序里也写了 rpath，这里双保险）
export LD_LIBRARY_PATH=/userdata/mpp_build/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}

# $# = 参数个数；没参数时用默认视频
if [ $# -eq 0 ]; then
    set -- "$DEFAULT_MEDIA_PATH"
fi

"$APP_DIR/day6_malloc_mpp_buffer_type" "$@" >> "$LOG_FILE" 2>&1 &
appPid=$!
echo "==== $(date '+%F %T') 开始 pid=${appPid} 参数=[$*]" >> "$LOG_FILE"

wait "$appPid"
exitCode=$?
echo "==== $(date '+%F %T') 结束 pid=${appPid} 退出码=${exitCode}" >> "$LOG_FILE"
