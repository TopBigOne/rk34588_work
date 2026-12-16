#!/bin/sh
# 来源：N0_work/n0_nvr_mosaic/claude_reference/第02周_N0_M4和M5上板/run_on_board_with_mac.sh
# 把编译好的 RTSP 服务端通过 USB（adb）传到 RK3588 开发板并运行，并把 Mac 的 8554 端口转发到板子的 8554。
# 用法：./run_on_board_with_mac.sh m1 [文件] | m2 [文件] | m3 file [文件] [--loop] | m3 camera [h264|h265]
#       不带参数 = m3 file /userdata/av/out_720p.h265
# 然后在 Mac 另一个终端：ffplay -rtsp_transport tcp rtsp://localhost:8554/文件名（摄像头是 /camera）
# 低延迟看摄像头：ffplay -fflags nobuffer -flags low_delay -rtsp_transport tcp rtsp://localhost:8554/camera
# 可选环境变量：
#   ADB=/path/to/adb    不用 PATH 里的 adb 时指定
#   ADB_SERIAL=xxxx     同时连了多台 adb 设备时，指定板子的序列号（adb devices 第一列）

BIN_NAME=rtsp_server_m1
BUILD_DIR=${BUILD_DIR:-cmake-build-rk3588-debug}
REMOTE_DIR=/tmp/CLion/run
RTSP_PORT=8554
BOARD_MPP_LIB=/userdata/mpp_build/lib

cd "$(dirname "$0")" || exit 1
LOCAL_BIN="$BUILD_DIR/$BIN_NAME"

ADB=${ADB:-adb}
if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "找不到 adb：请把 adb 加到 PATH 里（Ubuntu: sudo apt install adb），或者设置 ADB=adb的路径" >&2
    exit 1
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
"$CMAKE" --build "$BUILD_DIR" --target "$BIN_NAME" || exit 1

if [ ! -f "$LOCAL_BIN" ]; then
    echo "找不到 ${LOCAL_BIN}，请先编译（Cmd+F9）" >&2
    exit 1
fi

$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi

# 所有 adb shell 都加 < /dev/null：不让 adb 读终端输入（2026-10-18 实测，粘贴多行命令时会被吃掉）
$ADB shell "mkdir -p $REMOTE_DIR" < /dev/null || exit 1
# 先杀掉上次没退出的旧进程：它还占着 8554 的话，新进程 bind 会报 Address already in use（2026-12-16 实测）。
# 上次脚本被强行结束（没走到 cleanup）、或者别的终端也在跑时，就会留下旧进程。没有旧进程时 killall 报错，忽略
$ADB shell "killall $BIN_NAME; sleep 0.3" < /dev/null >/dev/null 2>&1
$ADB push "$LOCAL_BIN" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1

# 端口转发：Mac 的 localhost:8554 → 板子的 8554。adb 只能转发 TCP，所以 RTP 必须走 RTSP 的 TCP 连接（interleaved）
$ADB forward tcp:$RTSP_PORT tcp:$RTSP_PORT || exit 1
# 脚本退出（包括 Ctrl+C）时撤掉转发；板子上的程序也一起杀掉，免得下次端口被占
cleanup() {
    $ADB forward --remove tcp:$RTSP_PORT >/dev/null 2>&1
    $ADB shell "killall $BIN_NAME" < /dev/null >/dev/null 2>&1
}
trap cleanup EXIT INT TERM

echo "=== 通过 USB 在板子上运行 $REMOTE_DIR/$BIN_NAME $*（Mac 上连 rtsp://localhost:${RTSP_PORT}/...） ==="
$ADB shell "LD_LIBRARY_PATH=$BOARD_MPP_LIB $REMOTE_DIR/$BIN_NAME $*" < /dev/null
