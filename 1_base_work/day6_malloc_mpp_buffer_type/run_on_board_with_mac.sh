#!/bin/sh
# 编译 day6_malloc_mpp_buffer_type，通过 USB（adb）传到 RK3588 开发板上运行。不走网络，不需要板子 IP。
# 用法：
#   ./run_on_board_with_mac.sh [程序参数...]
# 例：
#   ./run_on_board_with_mac.sh                                              播放器，播默认视频，半内部分配
#   ./run_on_board_with_mac.sh /userdata/xxx.mp4 --buffer-mode=ext-dma-heap 播放器，指定视频和内存配置
#   ./run_on_board_with_mac.sh m1 /userdata/xxx.mp4 /userdata/m1.nv12 300 ext-drm-dumb   只解前 300 帧存 NV12
# 内存配置：pure-internal | half-internal | ext-dma-heap | ext-drm-dumb（播放器里也可以点「内存配置」按钮换）
# 可选环境变量：
#   ADB_SERIAL=xxxx               同时连了多台 adb 设备时，指定板子的序列号（adb devices 第一列）
#   PLAYER_ALSA_DEVICE=plughw:1,0 指定声卡，原样传给板子上的程序
#   PLAYER_SCREENSHOT_PATH=/tmp/day6_player.png  调试用：播放器启动 3 秒后把窗口截图存到板子上的这个路径

BIN_NAME=day6_malloc_mpp_buffer_type
BUILD_DIR=cmake-build-rk3588-debug
REMOTE_DIR=/tmp/CLion/run

# 连上板子桌面（weston）要用的 3 个环境变量（2026-11-17 day7 实测：weston 的 socket 是 /var/run/wayland-0）：
#   XDG_RUNTIME_DIR   Wayland 连接文件（socket）所在的目录
#   WAYLAND_DISPLAY   socket 的文件名
#   QT_QPA_PLATFORM   Qt 用哪个显示插件，wayland → /usr/lib/qt/plugins/platforms/libqwayland-egl.so
# LD_LIBRARY_PATH：优先用自己编译的新版 MPP（程序里也写了 rpath，这里双保险）
BOARD_ENV="XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland LD_LIBRARY_PATH=/userdata/mpp_build/lib"
if [ -n "$PLAYER_ALSA_DEVICE" ]; then
    BOARD_ENV="$BOARD_ENV PLAYER_ALSA_DEVICE=$PLAYER_ALSA_DEVICE"
fi
if [ -n "$PLAYER_SCREENSHOT_PATH" ]; then
    BOARD_ENV="$BOARD_ENV PLAYER_SCREENSHOT_PATH=$PLAYER_SCREENSHOT_PATH"
fi

cd "$(dirname "$0")" || exit 1
LOCAL_BIN="$BUILD_DIR/$BIN_NAME"

ADB=adb
if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "找不到 adb：请把 adb 加到 PATH 里" >&2
    exit 1
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

# 第 1 步 编译（用 CLion 自带的 cmake；编译目录还没生成时先配置一次）
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_BUILD_TYPE=Debug -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" --target "$BIN_NAME" || exit 1

# 第 2 步 确认板子连上了
$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi

# 第 3 步 播放器模式要有 weston（m1、m3 不需要）。所有 adb shell 都加 < /dev/null：不让 adb 读终端输入。
#   这块板子的 adbd 不把板子上命令的退出码传回来（2026-11-18 实测），所以看输出的文字，不看退出码
if [ "$1" != "m1" ] && [ "$1" != "m3" ]; then
    WESTON_PID=$($ADB shell "pidof weston" < /dev/null | tr -d '\r')
    if [ -z "$WESTON_PID" ]; then
        echo "板子上的 weston（桌面）没在运行，窗口没地方显示。先在板子上执行 /etc/init.d/S49weston start 或重启板子" >&2
        exit 1
    fi
fi

# 第 4 步 推程序、运行
$ADB shell "mkdir -p $REMOTE_DIR" < /dev/null || exit 1
$ADB push "$LOCAL_BIN" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
echo "=== 通过 USB 在板子上运行 $REMOTE_DIR/$BIN_NAME $* ==="
exec $ADB shell "$BOARD_ENV $REMOTE_DIR/$BIN_NAME $*" < /dev/null
