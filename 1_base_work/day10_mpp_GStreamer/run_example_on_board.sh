#!/bin/sh
# 编译 day10_mpp_GStreamer（4 个 GStreamer 示例在一个程序里），通过 USB（adb）传到 RK3588 开发板上运行。不走网络，不需要板子 IP。
# 用法：
#   ./run_example_on_board.sh <示例> [示例参数...]
# 例：
#   ./run_example_on_board.sh gst01        一行字符串建 pipeline，MPP 硬解默认测试片源
#   ./run_example_on_board.sh gst02        手动建 pipeline，打印动态 pad 和每帧 buffer 信息
#   ./run_example_on_board.sh gst03        appsink 取出前 30 帧存成 NV12，并拉回 Mac 的 output/
#   ./run_example_on_board.sh gst03 /userdata/day8_media/yequ_640x480.mp4 60
#   ./run_example_on_board.sh gst04        appsrc 推 300 帧给 mpph264enc，并拉回 Mac 的 output/
#   ./run_example_on_board.sh all          用默认参数依次跑 gst01～gst04
# 可选环境变量：
#   ADB_SERIAL=xxxx     同时连了多台 adb 设备时，指定板子的序列号（adb devices 第一列）
#   GST_LOG_LEVEL=5     打开 mpp 插件的日志（0～9，5 = DEBUG）。分类名见 gstmpp.c、gstmppdec.c 等的 GST_DEBUG_CATEGORY_INIT
#   USE_NEW_MPP_LIB=1   让 mpp 插件加载 /userdata/mpp_build/lib 里自己编的新版 MPP。
#                       默认不设：插件是跟板子 /usr/lib 里出厂的 MPP 一起编出来的，先用原配的库（推断，未实测两者差别）

BIN_NAME=day10_mpp_GStreamer
BUILD_DIR=cmake-build-rk3588-debug
REMOTE_DIR=/tmp/CLion/run
REMOTE_OUTPUT_DIR=/tmp/day10_gst

cd "$(dirname "$0")" || exit 1

if [ $# -lt 1 ]; then
    echo "用法：$0 <示例> [示例参数...]，示例：gst01、gst02、gst03、gst04、all" >&2
    exit 1
fi
EXAMPLE_NAME=$1

ADB=adb
if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "找不到 adb：请把 adb 加到 PATH 里" >&2
    exit 1
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

BOARD_ENV=""
if [ -n "$GST_LOG_LEVEL" ]; then
    BOARD_ENV="$BOARD_ENV GST_DEBUG=mpp*:$GST_LOG_LEVEL"
fi
if [ "$USE_NEW_MPP_LIB" = "1" ]; then
    BOARD_ENV="$BOARD_ENV LD_LIBRARY_PATH=/userdata/mpp_build/lib"
fi

# 第 1 步 编译（用 CLion 自带的 cmake；编译目录还没生成时先配置一次）
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/CMakeCache.txt" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" --target "$BIN_NAME" -j8 || exit 1

# 第 2 步 确认板子连上了
$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi

# 第 3 步 推程序、运行。所有 adb shell 都加 < /dev/null：不让 adb 读终端输入
$ADB shell "mkdir -p $REMOTE_DIR $REMOTE_OUTPUT_DIR" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
echo "=== 通过 USB 在板子上运行 $REMOTE_DIR/$BIN_NAME $* ==="
$ADB shell "$BOARD_ENV $REMOTE_DIR/$BIN_NAME $*" < /dev/null

# 第 4 步 gst03、gst04 会在板子上生成文件，拉回 Mac 方便查看（只拉默认输出路径）
pullGst03Output() {
    $ADB pull "$REMOTE_OUTPUT_DIR/gst03_decoded_nv12.yuv" output/ >/dev/null 2>&1 &&
        echo "已拉回：$(pwd)/output/gst03_decoded_nv12.yuv（ffplay -f rawvideo -pixel_format nv12 -video_size 640x480 output/gst03_decoded_nv12.yuv）"
}
pullGst04Output() {
    $ADB pull "$REMOTE_OUTPUT_DIR/gst04_encoded_1280x720.h264" output/ >/dev/null 2>&1 &&
        echo "已拉回：$(pwd)/output/gst04_encoded_1280x720.h264（ffplay output/gst04_encoded_1280x720.h264）"
}
mkdir -p output
case "$EXAMPLE_NAME" in
    gst03) pullGst03Output ;;
    gst04) pullGst04Output ;;
    all)   pullGst03Output; pullGst04Output ;;
esac
