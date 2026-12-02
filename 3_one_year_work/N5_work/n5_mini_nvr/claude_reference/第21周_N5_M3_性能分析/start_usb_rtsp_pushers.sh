#!/bin/bash
# 只用 USB 给板子送 4 路 RTSP（板子没网线、adbd 又不支持 adb reverse 时用）：
# 板子上 n5_mini_nvr 监听 0.0.0.0:8554～8557（configs/nvr_usb.conf），Mac 上 adb forward tcp:855N tcp:855N，
# 4 个 ffmpeg 用 RTSP 推流（ANNOUNCE / RECORD，RTP 走同一条 TCP）推到 rtsp://127.0.0.1:855N/chN，经 USB 到板子。
# 每路一个“断了就 1 秒后重推”的循环：板子程序先起后起、重启都没关系。
#
# 用法：./start_usb_rtsp_pushers.sh start            4 路都起
#       ./start_usb_rtsp_pushers.sh stop             全停
#       ./start_usb_rtsp_pushers.sh stop-one 2       只停第 2 路（断线测试；M4 的 chaos.sh 用）
#       ./start_usb_rtsp_pushers.sh start-one 2
#       ./start_usb_rtsp_pushers.sh status
# 4 路（2 路 H.264、2 路 H.265），第一次 start 时生成到 rk_test_data/n5_generated/：
#   ch0 H.264 30 fps：aaa.264 原样封装（它本来就没有 B 帧）；测检测换有人的片子：CH0_INPUT=裸流路径 CH0_FPS=帧率
#   ch1 H.264 15 fps：n0_ch1_15fps.h264 重编（原片有 B 帧）
#   ch2 H.265 30 fps：aaa.264 重编
#   ch3 H.265 60 fps：n0_ch2_60fps.h264 重编
# 两条 2026-11-29 实测出来的坑：
#   ① 裸流 .h264/.h265 不能 -stream_loop：回到开头时 Seek to start failed，推完一遍 ffmpeg 就退出（板子上每 60 秒断一次）
#      → 片子封装成 MKV（能 seek）再循环推
#   ② 录像要求没有 B 帧（IPC 一般也不开）。Mac 上的 FFmpeg 4.4 的 videotoolbox 不理 -bf 0，H.265 照样出 B 帧；
#      用户自己编的 FFmpeg 6.0 理 → 重编都用 6.0，编完检查确实没有 B 帧
DATA_DIR=/Users/dev/Documents/AV/rk_test_data
FFMPEG=/usr/local/ffmpeg/4.4/bin/ffmpeg
FFMPEG_ENCODER=/Users/dev/Documents/AV/third_lib/FFmpeg-6.0/ffmpeg
FFPROBE=/usr/local/ffmpeg/4.4/bin/ffprobe
STATE_DIR=${STATE_DIR:-/tmp/n5_usb_pushers}
GENERATED_DIR=$DATA_DIR/n5_generated
CH0_INPUT=${CH0_INPUT:-$DATA_DIR/aaa.264}
CH0_FPS=${CH0_FPS:-30}
ADB=${ADB:-adb}
[ -n "${ADB_SERIAL:-}" ] && ADB="$ADB -s $ADB_SERIAL"

# 第 N 路推哪个文件（都是 MKV，带时间戳、能 seek）
describeChannel() {
    case $1 in
        0) echo "$GENERATED_DIR/ch0_h264_${CH0_FPS}fps_$(basename "$CH0_INPUT").mkv" ;;
        1) echo "$GENERATED_DIR/ch1_h264_15fps_nob.mkv" ;;
        2) echo "$GENERATED_DIR/ch2_h265_30fps_nob.mkv" ;;
        3) echo "$GENERATED_DIR/ch3_h265_60fps_nob.mkv" ;;
    esac
}

# 生成一路的 MKV。codec = copy / h264 / h265；重编时码率 4M、-bf 0、每 2 秒一个 IDR（-g = 2 × 帧率）
makeChannelFile() {
    local inputPath=$1 fps=$2 codec=$3 outputPath=$4
    [ -f "$outputPath" ] && return 0
    mkdir -p "$GENERATED_DIR"
    echo "生成 $(basename "${outputPath}")（${codec}，${fps} fps）"
    local codecArgs="-c:v copy"
    [ "$codec" = h264 ] && codecArgs="-c:v h264_videotoolbox -b:v 4M -bf 0 -g $((fps * 2))"
    [ "$codec" = h265 ] && codecArgs="-c:v hevc_videotoolbox -b:v 4M -bf 0 -g $((fps * 2)) -tag:v hvc1"
    # -r 放在 -i 前面：裸流没有时间戳，按这个帧率造
    "$FFMPEG_ENCODER" -hide_banner -loglevel error -y -r "$fps" -i "$inputPath" $codecArgs "$outputPath" || { rm -f "$outputPath"; return 1; }
    local bFrameCount
    bFrameCount=$("$FFPROBE" -v error -read_intervals %+#300 -select_streams v -show_entries frame=pict_type -of csv=p=0 "$outputPath" | grep -c B)
    if [ "$bFrameCount" != 0 ]; then
        echo "$(basename "${outputPath}") 前 300 帧里有 ${bFrameCount} 个 B 帧：录像要求没有 B 帧" >&2
        rm -f "$outputPath"
        return 1
    fi
}

makeAllChannelFiles() {
    makeChannelFile "$CH0_INPUT" "$CH0_FPS" copy "$(describeChannel 0)" &&
        makeChannelFile "$DATA_DIR/n0_ch1_15fps.h264" 15 h264 "$(describeChannel 1)" &&
        makeChannelFile "$DATA_DIR/aaa.264" 30 h265 "$(describeChannel 2)" &&
        makeChannelFile "$DATA_DIR/n0_ch2_60fps.h264" 60 h265 "$(describeChannel 3)"
}

isRunning() { [ -f "$1" ] && kill -0 "$(cat "$1")" 2>/dev/null; }

startChannel() {
    local channelIndex=$1
    local pidFile=$STATE_DIR/ch$channelIndex.pid
    local port=$((8554 + channelIndex))
    isRunning "$pidFile" && { echo "ch${channelIndex} 已经在推"; return 0; }
    local inputPath
    inputPath=$(describeChannel "$channelIndex")
    [ -f "$inputPath" ] || { echo "ch${channelIndex} 的输入文件不存在：${inputPath}" >&2; return 1; }
    $ADB forward "tcp:$port" "tcp:$port" >/dev/null || { echo "adb forward ${port} 失败（板子连着吗？）" >&2; return 1; }
    # -re：按时间戳实时推；-stream_loop -1：无限循环（输入是 MKV 才能循环，见开头 ①）
    # -rtsp_transport tcp：RTP 走 RTSP 那条 TCP（interleaved），adb forward 只能转 TCP
    (
        while true; do
            "$FFMPEG" -hide_banner -loglevel error -re -stream_loop -1 -i "$inputPath" \
                -c copy -f rtsp -rtsp_transport tcp "rtsp://127.0.0.1:$port/ch$channelIndex"
            echo "$(date '+%H:%M:%S') ch${channelIndex} 推流断开（板子没在监听？），1 秒后重推"
            sleep 1
        done
    ) > "$STATE_DIR/ch$channelIndex.log" 2>&1 &
    echo $! > "$pidFile"
    echo "ch${channelIndex}：$(basename "${inputPath}") → 板子 0.0.0.0:${port}"
}

stopChannel() {
    local pidFile=$STATE_DIR/ch$1.pid
    if isRunning "$pidFile"; then
        local loopPid
        loopPid=$(cat "$pidFile")
        pkill -P "$loopPid" 2>/dev/null # 先杀循环里正在跑的 ffmpeg
        kill "$loopPid" 2>/dev/null
        echo "ch$1 停了"
    fi
    rm -f "$pidFile"
}

mkdir -p "$STATE_DIR"
case ${1:-} in
    start)
        makeAllChannelFiles || exit 1
        for channelIndex in 0 1 2 3; do startChannel $channelIndex || exit 1; done ;;
    stop) for channelIndex in 0 1 2 3; do stopChannel $channelIndex; done ;;
    stop-one) stopChannel "${2:?要给第几路}" ;;
    start-one) startChannel "${2:?要给第几路}" ;;
    status)
        for channelIndex in 0 1 2 3; do
            isRunning "$STATE_DIR/ch$channelIndex.pid" && state=在推 || state=停着
            echo "ch${channelIndex}：${state}；最近日志：$(tail -1 "$STATE_DIR/ch$channelIndex.log" 2>/dev/null)"
        done ;;
    *) sed -n '2,15p' "$0"; exit 1 ;;
esac
