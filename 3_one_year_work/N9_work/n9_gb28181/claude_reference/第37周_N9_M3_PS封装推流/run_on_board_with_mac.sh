#!/bin/sh
# 来源：第36周_N9_M1M2_国标平台和注册/run_on_board_with_mac.sh。
# 编译 → adb push → adb shell 运行，程序上传和启动走 USB；SIP、RTP 走板子的网口（adb 转发不了 UDP）。
# 用法：./run_on_board_with_mac.sh m2 <Mac的局域网IP>
#       ./run_on_board_with_mac.sh m3file                                 /userdata/av/aaa.264 → /userdata/av/n9_out.ps
#       ./run_on_board_with_mac.sh m3 <Mac的局域网IP>                     注册后等平台点播
#       ./run_on_board_with_mac.sh m3 <Mac的局域网IP> 8116 12345678 --drop 50   故障注入：每 50 个 RTP 包丢 1 个
#       ./run_on_board_with_mac.sh m3rtp <Mac的局域网IP> 30000 60          不走 SIP，直接推 RTP/PS 60 秒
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
