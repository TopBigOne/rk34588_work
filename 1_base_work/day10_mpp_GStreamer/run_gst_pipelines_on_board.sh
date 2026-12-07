#!/bin/sh
# 通过 USB（adb）在 RK3588 开发板上跑 GStreamer 命令，学习 gstreamer-rockchip 的 MPP 插件。不走网络，不需要板子 IP。
# 用法：
#   ./run_gst_pipelines_on_board.sh check     确认板子上有 gst-launch-1.0，并列出 Rockchip 注册的 mpp 元素
#   ./run_gst_pipelines_on_board.sh inspect   打印 mppvideodec、mpph264enc 的 pad、caps 和属性
#   ./run_gst_pipelines_on_board.sh decode    mp4 → 解封装 → mppvideodec 硬解 → 丢弃画面，只打印帧率
#   ./run_gst_pipelines_on_board.sh encode    测试图案 → mpph264enc 硬编码 → 写成 .h264 文件，再拉回 Mac
#   ./run_gst_pipelines_on_board.sh all       依次跑上面四项
# 可选环境变量：
#   ADB_SERIAL=xxxx     同时连了多台 adb 设备时，指定板子的序列号（adb devices 第一列）
#   GST_LOG_LEVEL=5     打开 mpp 插件的日志（0～9，5 = DEBUG），会输出很多行，第一次看建议用 4
#   MEDIA_PATH=xxx      decode 用的视频，默认 /userdata/day8_media/yequ_640x480.mp4
#   USE_NEW_MPP_LIB=1   让 mpp 插件加载 /userdata/mpp_build/lib 里自己编的新版 MPP（默认用板子出厂的）

DEFAULT_MEDIA_PATH=/userdata/day8_media/yequ_640x480.mp4
MEDIA_PATH=${MEDIA_PATH:-$DEFAULT_MEDIA_PATH}
REMOTE_OUTPUT_DIR=/tmp/day10_gst
REMOTE_ENCODED_PATH=$REMOTE_OUTPUT_DIR/videotestsrc_1280x720.h264

cd "$(dirname "$0")" || exit 1

ADB=adb
if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "找不到 adb：请把 adb 加到 PATH 里" >&2
    exit 1
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

# 板子上运行要的环境变量：
#   GST_DEBUG        GStreamer 的日志开关，格式是"分类名:级别"。mpp 插件注册的分类有
#                    mpp、mppdec、mppvideodec、mppenc、mpph264enc（见各 .c 文件里的 GST_DEBUG_CATEGORY_INIT），
#                    写 mpp*:5 就把这几个分类都打开到 DEBUG 级别
#   LD_LIBRARY_PATH  只在 USE_NEW_MPP_LIB=1 时设：让 mpp 插件加载 /userdata/mpp_build/lib 里自己编的新版 MPP。
#                    默认不设：插件是跟板子 /usr/lib 里出厂的 MPP 一起编出来的，先用原配的库（推断，未实测两者差别）
BOARD_ENV=""
if [ -n "$GST_LOG_LEVEL" ]; then
    BOARD_ENV="$BOARD_ENV GST_DEBUG=mpp*:$GST_LOG_LEVEL"
fi
if [ "$USE_NEW_MPP_LIB" = "1" ]; then
    BOARD_ENV="$BOARD_ENV LD_LIBRARY_PATH=/userdata/mpp_build/lib"
fi

# 第 0 步 确认板子连着
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 看不到板子：检查 OTG 线是否插在 TypeC0 口，再运行 adb devices" >&2
    exit 1
fi

# 在板子上执行一条命令，并把命令本身先打印出来，方便对照输出
runOnBoard() {
    echo ""
    echo ">>> 板子上执行：$1"
    $ADB shell "$BOARD_ENV $1"
}

# check：板子的系统里有没有 GStreamer、有没有 Rockchip 的 mpp 插件
checkGstreamerInstalled() {
    if ! $ADB shell "command -v gst-launch-1.0" >/dev/null 2>&1; then
        echo "板子上没有 gst-launch-1.0：当前系统镜像没装 GStreamer" >&2
        return 1
    fi
    runOnBoard "gst-launch-1.0 --version"
    # gst-inspect-1.0 不带参数时列出所有元素，每行是"插件名:  元素名: 说明"
    runOnBoard "gst-inspect-1.0 | grep -i -E 'mpp|rkximage|kmssrc'"
}

# inspect：看元素的 pad 模板（能接什么格式）和属性（能调什么参数）
inspectMppElements() {
    runOnBoard "gst-inspect-1.0 mppvideodec"
    runOnBoard "gst-inspect-1.0 mpph264enc"
}

# decode：mp4 → qtdemux（解封装）→ h264parse（整理成完整的帧）→ mppvideodec（硬解）→ fpsdisplaysink（只统计帧率）
#   fpsdisplaysink 的 video-sink=fakesink：画面直接丢弃，不显示，这样测到的是纯解码速度
#   sync=false：不按时间戳等待，能解多快就解多快（默认会按 25fps 之类的节奏播放）
#   -v：打印每个元素协商出来的 caps（格式、分辨率），以及 fpsdisplaysink 的帧率
decodeMp4WithMpp() {
    if ! $ADB shell "test -f $MEDIA_PATH"; then
        echo "板子上没有 $MEDIA_PATH：到 day8_qt_player 目录运行 make_test_media.sh 再推上去" >&2
        return 1
    fi
    runOnBoard "gst-launch-1.0 -v filesrc location=$MEDIA_PATH ! qtdemux ! h264parse ! mppvideodec ! fpsdisplaysink video-sink=fakesink text-overlay=false sync=false"
}

# encode：videotestsrc（测试图案）→ capsfilter（指定 NV12 1280x720 30fps）→ mpph264enc（硬编码）→ h264parse → filesink（写文件）
#   num-buffers=300：只产生 300 帧（30fps 下 10 秒），然后发 EOS，pipeline 自己结束
#   bps=4000000：目标码率 4 Mbps（mpph264enc 的属性，见 gstmppenc.c:1381）
#   gop=30：每 30 帧一个 I 帧（见 gstmppenc.c:1369）
encodeTestPatternWithMpp() {
    runOnBoard "mkdir -p $REMOTE_OUTPUT_DIR"
    runOnBoard "gst-launch-1.0 -e videotestsrc num-buffers=300 ! video/x-raw,format=NV12,width=1280,height=720,framerate=30/1 ! mpph264enc bps=4000000 gop=30 ! h264parse ! filesink location=$REMOTE_ENCODED_PATH"
    runOnBoard "ls -l $REMOTE_ENCODED_PATH"
    mkdir -p output
    $ADB pull "$REMOTE_ENCODED_PATH" output/ && echo "已拉回 Mac：$(pwd)/output/$(basename "$REMOTE_ENCODED_PATH")（可以用 ffplay 打开看）"
}

case "${1:-all}" in
    check)   checkGstreamerInstalled ;;
    inspect) inspectMppElements ;;
    decode)  decodeMp4WithMpp ;;
    encode)  encodeTestPatternWithMpp ;;
    all)
        checkGstreamerInstalled || exit 1
        inspectMppElements
        decodeMp4WithMpp
        encodeTestPatternWithMpp
        ;;
    *)
        echo "不认识的参数：$1（可用：check、inspect、decode、encode、all）" >&2
        exit 1
        ;;
esac
