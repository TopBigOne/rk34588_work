#!/bin/bash
# 编译 → push 程序和 configs/ → 板子上运行
# 用法：./run_on_board_with_mac.sh probe [秒数]          同时拉 4 路（先 ./start_rtsp_sources_on_mac.sh start），默认 60 秒
#       ./run_on_board_with_mac.sh check-config [配置名]  默认 nvr.conf；还有 bad_empty_url.conf、bad_two_detect.conf、bad_missing_root.conf
# 环境变量：BUILD_DIR（默认 build）、ADB_SERIAL（同时连了多台 adb 设备时指定板子）

BIN_NAME=n5_mini_nvr
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
BOARD_CONFIG_DIR=/userdata/n5/configs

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

$ADB shell "mkdir -p $REMOTE_DIR $BOARD_CONFIG_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
$ADB push configs/. "$BOARD_CONFIG_DIR/" >/dev/null || exit 1

case $1 in
    probe)
        DURATION_SECONDS=${2:-60}
        $ADB reverse tcp:8554 tcp:8554 >/dev/null || exit 1   # 板子 127.0.0.1:8554 → Mac 上的 SRS
        ARGS="probe $DURATION_SECONDS rtsp://127.0.0.1:8554/live/ch0 rtsp://127.0.0.1:8554/live/ch1 \
rtsp://127.0.0.1:8554/live/ch2 rtsp://127.0.0.1:8554/live/ch3"
        ;;
    check-config)
        ARGS="check-config $BOARD_CONFIG_DIR/${2:-nvr.conf}"
        ;;
    *)
        sed -n '2,5p' "$0"
        exit 1
        ;;
esac
echo "=== 板子上运行 $BIN_NAME $ARGS ==="
# . /etc/profile：带上 TZ（不然录像文件名是 UTC，计划风险 9）
exec $ADB shell ". /etc/profile; $REMOTE_DIR/$BIN_NAME $ARGS" < /dev/null
