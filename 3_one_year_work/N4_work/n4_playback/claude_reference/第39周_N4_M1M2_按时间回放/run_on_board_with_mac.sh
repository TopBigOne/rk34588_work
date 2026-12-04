#!/bin/sh
# 来源：N3 第 14 周的 run_on_board_with_mac.sh。编译 → adb push → adb shell 运行，全程走 USB。
# 用法：./run_on_board_with_mac.sh list
#       ./run_on_board_with_mac.sh m1 selftest
#       ./run_on_board_with_mac.sh m1 0 random
#       ./run_on_board_with_mac.sh m1 0 '"2026-11-29 15:30:42"'      时间里有空格，要两层引号
#       ./run_on_board_with_mac.sh m2 0 1795937442000
# 先 . /etc/profile：拿到 TZ=CST-8，本地时间才对。MPP 库走 rpath（/userdata/mpp_build/lib）
BIN_NAME=n4_playback
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run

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

$ADB shell "mkdir -p $REMOTE_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
echo "=== 板子上运行 $BIN_NAME $* ==="
exec $ADB shell ". /etc/profile; $REMOTE_DIR/$BIN_NAME $*" < /dev/null
