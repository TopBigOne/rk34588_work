#!/bin/sh
# 来源：N4_work/n4_playback/claude_reference/第39周_N4_M1M2_按时间回放/run_on_board_with_mac.sh。
# 编译 → adb push → adb shell 运行，程序上传和启动走 USB；SIP 走板子的网口（adb 转发不了 UDP）。
# 用法：./run_on_board_with_mac.sh m2 <Mac的局域网IP>
#       ./run_on_board_with_mac.sh m2 <Mac的局域网IP> 8116 错误密码      故障注入：密码写错
#       ./run_on_board_with_mac.sh m2 <Mac的局域网IP> 8116 12345678 -v   打印 SIP 报文全文
BIN_NAME=n9_gb28181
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
# -t：分配终端，Mac 这边 Ctrl+C 能传到板子上的程序，程序才会发注销（Expires: 0）再退出
exec $ADB shell -t ". /etc/profile; $REMOTE_DIR/$BIN_NAME $*"
