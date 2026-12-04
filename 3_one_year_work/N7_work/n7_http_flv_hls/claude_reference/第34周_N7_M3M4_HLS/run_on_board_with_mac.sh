#!/bin/sh
# 来源：3_one_year_work/N4_work/n4_playback/claude_reference/第39周_N4_M1M2_按时间回放/run_on_board_with_mac.sh
# 编译 → adb push 程序和网页 → adb forward tcp:8080 → adb shell 运行，全程走 USB。
# 用法：./run_on_board_with_mac.sh m1                 写 /userdata/av/n7_m1.flv（300 帧）
#       ./run_on_board_with_mac.sh m2                 HTTP-FLV，Ctrl+C 退出
#       ./run_on_board_with_mac.sh m2 /userdata/av/n7_gop30_1080p.h264 /tmp/CLion/run/n7_web 60   跑 60 秒自己退出
#       （参数照 main.cpp 的顺序；经过 adb shell 后空字符串参数会丢，所以要写全，不能用 "" 占位）
#       ./run_on_board_with_mac.sh m3                 HTTP-FLV + HLS（2 秒分片，/tmp/n7_hls），Ctrl+C 退出
#       ./run_on_board_with_mac.sh m3 /userdata/av/n7_gop30_1080p.h264 /tmp/CLion/run/n7_web 0 6000   6 秒分片
# 先跑一次 prepare_test_stream_on_board.sh（生成 /userdata/av/n7_gop30_1080p.h264）
BIN_NAME=n7_http_flv_hls
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
REMOTE_WEB_DIR=$REMOTE_DIR/n7_web
HTTP_PORT=8080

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
$ADB shell "[ -f /userdata/av/n7_gop30_1080p.h264 ]" < /dev/null ||
    echo "板子上没有 /userdata/av/n7_gop30_1080p.h264，先跑 ./prepare_test_stream_on_board.sh" >&2

$ADB shell "mkdir -p $REMOTE_DIR $REMOTE_WEB_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB push web/. "$REMOTE_WEB_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
# Mac 的 localhost:8080 → 板子的 8080（HTTP 是 TCP，adb 能转）
$ADB forward tcp:$HTTP_PORT tcp:$HTTP_PORT >/dev/null || exit 1
echo "=== 板子上运行 $BIN_NAME $*（浏览器打开 http://localhost:$HTTP_PORT/）==="
# 不加 -t：Ctrl+C 只会断开 adb，板子上的进程收不到信号；所以 m2/m3 退出后再 kill 一次兜底
$ADB shell ". /etc/profile; $REMOTE_DIR/$BIN_NAME $*" < /dev/null
RET=$?
$ADB shell "pkill -INT $BIN_NAME" < /dev/null >/dev/null 2>&1
exit $RET
