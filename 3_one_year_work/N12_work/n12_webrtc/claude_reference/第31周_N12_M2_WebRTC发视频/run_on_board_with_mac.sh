#!/bin/sh
# 编译 → adb push 程序 → adb forward tcp:8000（WebSocket 信令）→ adb shell 运行，控制面全走 USB。
# 媒体（ICE/DTLS/SRTP，UDP）走局域网：板子要插网线，和 Mac 在同一个局域网。
# 用法：./run_on_board_with_mac.sh m0
#       ./run_on_board_with_mac.sh m1 stdin      手动复制粘贴 SDP（交互式，用 adb shell -t）
#       ./run_on_board_with_mac.sh m1 ws         网页 WebSocket 自动交换
#       ./run_on_board_with_mac.sh m2 camera     摄像头 → MPP → WebRTC（网页点“连接”，刷新网页会重新连）
#       ./run_on_board_with_mac.sh m2 camera --no-pli-idr     对比：收到 PLI 不出 IDR，首帧要等多久
#       ./run_on_board_with_mac.sh m2 camera --baseline       对比：Baseline profile
#       ./run_on_board_with_mac.sh m2 file /userdata/av/aaa.264   没摄像头时用文件
# 网页：另开一个终端 python3 -m http.server 8081 -d web，Chrome 打开 http://localhost:8081/webrtc_viewer.html
# 可选环境变量：BUILD_DIR（默认 build）、ADB_SERIAL、RTC_LOG=verbose|debug|info|warning
BIN_NAME=n12_webrtc
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
SIGNALING_PORT=8000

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
"$CMAKE" --build "$BUILD_DIR" || exit 1

$ADB start-server >/dev/null 2>&1
$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子，先 adb devices 看看" >&2; exit 1; }
$ADB shell "[ -f /userdata/libdatachannel/lib/libdatachannel.so ]" < /dev/null ||
    { echo "板子上没有 libdatachannel，先跑 tools/build_libdatachannel_for_board.sh 和 tools/push_libdatachannel_to_board.sh" >&2; exit 1; }

$ADB shell "mkdir -p $REMOTE_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$BUILD_DIR/n12_test_receiver" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME $REMOTE_DIR/n12_test_receiver" < /dev/null || exit 1
$ADB forward tcp:$SIGNALING_PORT tcp:$SIGNALING_PORT >/dev/null || exit 1

BOARD_IP=$($ADB shell "ip -4 -o addr show eth0 2>/dev/null | awk '{print \$4}'" < /dev/null | tr -d '\r')
echo "=== 板子 eth0：${BOARD_IP:-（没有地址，媒体连不上：插网线）}"
echo "=== 板子上运行 $BIN_NAME $*"
if [ "$1" = "m1" ] && [ "${2:-stdin}" = "stdin" ]; then
    # 要往板子的 stdin 粘贴 answer：-t 分配终端，不能 < /dev/null
    exec $ADB shell -t "RTC_LOG=${RTC_LOG:-warning} $REMOTE_DIR/$BIN_NAME $*"
fi
# 不加 -t：Ctrl+C 只断开 adb，板子上的进程收不到信号，所以退出后再 pkill 一次兜底
$ADB shell "RTC_LOG=${RTC_LOG:-warning} $REMOTE_DIR/$BIN_NAME $*" < /dev/null
RET=$?
$ADB shell "pkill -INT $BIN_NAME" < /dev/null >/dev/null 2>&1
exit $RET
