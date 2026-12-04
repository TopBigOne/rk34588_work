#!/bin/bash
# 编译 → push 程序和 configs/ → 板子上运行
# 输入走 USB（2026-11-29 改）：板子监听 0.0.0.0:8554～8557，Mac 上 ./start_usb_rtsp_pushers.sh start 经 adb forward 推进来。
#   （原来的 start_rtsp_sources_on_mac.sh + adb reverse 用不了：板子的 adbd 不支持 adb reverse；以后接了网线可以改回拉 SRS）
# 用法：./run_on_board_with_mac.sh probe [秒数]          同时收 4 路，默认 60 秒
#       ./run_on_board_with_mac.sh check-config [配置名]  默认 nvr.conf；还有 bad_empty_url.conf、bad_two_detect.conf、bad_missing_root.conf
#       ./run_on_board_with_mac.sh run [配置名]           4 路录像 + 2×2 预览 + 检测（默认 nvr_usb.conf；要先起 weston）
#       ./run_on_board_with_mac.sh stop                   让板子上的 n5_mini_nvr 按顺序退出（发 SIGINT，等它写完最后一段）
#   模型：第一次 run 时从 SDK 的 rknn_yolov5_demo push yolov5s-640-640.rknn 到 /userdata/n5/model/（照 N10）
# 环境变量：BUILD_DIR（默认 build）、ADB_SERIAL（同时连了多台 adb 设备时指定板子）

BIN_NAME=n5_mini_nvr
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
BOARD_CONFIG_DIR=/userdata/n5/configs
BOARD_MODEL_DIR=/userdata/n5/model
SDK=${SDK:-/Users/dev/Documents/AV/openedv/Tone_rk358/atk_dlrk3588_linux5.10}
DEMO_MODEL_PATH=$SDK/external/rknpu2/examples/rknn_yolov5_demo/model/RK3588/yolov5s-640-640.rknn

cd "$(dirname "$0")" || exit 1
ADB=${ADB:-adb}
command -v "$ADB" >/dev/null 2>&1 || { echo "找不到 adb" >&2; exit 1; }
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"

CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" --target "$BIN_NAME" || exit 1

$ADB start-server >/dev/null 2>&1
$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子，先 adb devices 看看" >&2; exit 1; }

if [ "$1" = "stop" ]; then
    # Ctrl+C 只会断开 Mac 上的 adb，板子上的程序不一定收到信号，所以单独给一个 stop
    $ADB shell "killall -INT $BIN_NAME" < /dev/null && echo "已发 SIGINT，板子上的程序会按顺序退出（最多等 5 秒 stimeout）"
    exit 0
fi

$ADB shell "mkdir -p $REMOTE_DIR $BOARD_CONFIG_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
$ADB push configs/. "$BOARD_CONFIG_DIR/" >/dev/null || exit 1

case $1 in
    probe)
        DURATION_SECONDS=${2:-60}
        ARGS="probe $DURATION_SECONDS rtsp://0.0.0.0:8554/ch0 rtsp://0.0.0.0:8555/ch1 \
rtsp://0.0.0.0:8556/ch2 rtsp://0.0.0.0:8557/ch3"
        ;;
    check-config)
        ARGS="check-config $BOARD_CONFIG_DIR/${2:-nvr.conf}"
        ;;
    run)
        WESTON_PID=$($ADB shell "pidof weston" < /dev/null | tr -d '\r')
        [ -n "$WESTON_PID" ] || { echo "板子上的 weston 没在运行，先 /etc/init.d/S49weston start" >&2; exit 1; }
        $ADB shell "mkdir -p $BOARD_MODEL_DIR" < /dev/null || exit 1
        # 不能用 adb shell 的退出码判断：这块板子的 adbd 不回传命令的退出码（2026-11-29 实测 adb shell false 也返回 0）
        if [ "$($ADB shell "test -f $BOARD_MODEL_DIR/yolov5s-640-640.rknn && echo yes" < /dev/null | tr -d '\r')" != yes ]; then
            echo "push $DEMO_MODEL_PATH → $BOARD_MODEL_DIR/"
            $ADB push "$DEMO_MODEL_PATH" "$BOARD_MODEL_DIR/" >/dev/null || exit 1
        fi
        $ADB shell "mkdir -p /tmp/n5_rec" < /dev/null || exit 1   # nvr_usb.conf 的录像根目录（内存盘）
        BOARD_ENV="XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland"
        ARGS="run $BOARD_CONFIG_DIR/${2:-nvr_usb.conf}"
        ;;
    *)
        sed -n '2,8p' "$0"
        exit 1
        ;;
esac
echo "=== 板子上运行 $BIN_NAME $ARGS ==="
# . /etc/profile：带上 TZ（不然录像文件名是 UTC，计划风险 9）
exec $ADB shell ". /etc/profile; $BOARD_ENV $REMOTE_DIR/$BIN_NAME $ARGS" < /dev/null
