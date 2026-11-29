#!/bin/sh
# 编译 → adb push → adb shell 运行（控制面走 USB）。ONVIF 的组播和 HTTP 走板子的网口：要插网线，和 IPC 在同一个网段。
# 用法：./run_on_board_with_mac.sh m1                                   组播发现
#       ./run_on_board_with_mac.sh m2 --user 用户 --password 密码        拿 RTSP 地址并拉流；结果写 /userdata/av/n8_discovered_channels.conf
#       ./run_on_board_with_mac.sh m2 --user 用户 --password 错的         故障注入 ①
#       ./run_on_board_with_mac.sh m2 --user 用户 --password 密码 --clock-skew 3600   故障注入 ②
# 没网线时先跑 ./test_on_board_loopback.sh（假 IPC 也在板子上）
BIN_NAME=n8_onvif
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run

cd "$(dirname "$0")" || exit 1
ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" || exit 1
$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子" >&2; exit 1; }
$ADB shell "mkdir -p $REMOTE_DIR /userdata/av" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$BUILD_DIR/fake_onvif_device" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME $REMOTE_DIR/fake_onvif_device" < /dev/null || exit 1
echo "=== 板子 eth0：$($ADB shell "ip -4 -o addr show eth0 2>/dev/null | awk '{print \$4}'" < /dev/null | tr -d '\r')"
exec $ADB shell "$REMOTE_DIR/$BIN_NAME $*" < /dev/null
