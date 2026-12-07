#!/bin/bash
# 给 N5 准备 4 路 RTSP 流（代替跳过的 N1）：Mac 上后台起 SRS 7，4 个 ffmpeg 循环推 RTMP 到 live/ch0～ch3，
# SRS 转成 RTSP（conf/rtsp.conf：rtmp_to_rtsp on）。板子通过 adb reverse 拉 rtsp://127.0.0.1:8554/live/chN。
#
# 用法：./start_rtsp_sources_on_mac.sh start          起 SRS + 4 路推流（已经在跑的不重复起）
#       ./start_rtsp_sources_on_mac.sh stop           全停
#       ./start_rtsp_sources_on_mac.sh stop-one 2     只停第 2 路推流（断线测试；M4 的 chaos.sh 用）
#       ./start_rtsp_sources_on_mac.sh start-one 2    恢复第 2 路
#       ./start_rtsp_sources_on_mac.sh status
#
# 4 路（2 路 H.264、2 路 H.265）：
#   ch0 H.264 aaa.264（1080p 30 fps）。要测检测就换成有人走动的片子：CH0_INPUT=路径 CH0_FPS=帧率
#   ch1 H.264 n0_ch1_15fps.h264（15 fps）
#   ch2 H.265 由 aaa.264 转出来（30 fps）
#   ch3 H.265 由 n0_ch2_60fps.h264 转出来（60 fps）
# H.265 只能用 FFmpeg 6.0 推：系统的 4.4 的 FLV 不支持 HEVC；6.0 这份把 HEVC 写成 FLV codec id 12，SRS 认（计划风险 10）

SRS_DIR=/Users/dev/Documents/AV/srs/trunk
DATA_DIR=/Users/dev/Documents/AV/rk_test_data
FFMPEG_H264=/usr/local/ffmpeg/4.4/bin/ffmpeg
FFMPEG_H265=/Users/dev/Documents/AV/third_lib/FFmpeg-6.0/ffmpeg
STATE_DIR=${STATE_DIR:-/tmp/n5_rtsp_sources}   # pid 和日志
GENERATED_DIR=$DATA_DIR/n5_generated            # 转出来的 H.265 片子（只转一次）

CH0_INPUT=${CH0_INPUT:-$DATA_DIR/aaa.264}
CH0_FPS=${CH0_FPS:-30}

# 第 N 路：输入文件 帧率 用哪个 ffmpeg
describeChannel() {
    case $1 in
        0) echo "$CH0_INPUT $CH0_FPS $FFMPEG_H264" ;;
        1) echo "$DATA_DIR/n0_ch1_15fps.h264 15 $FFMPEG_H264" ;;
        2) echo "$GENERATED_DIR/aaa_30fps.h265 30 $FFMPEG_H265" ;;
        3) echo "$GENERATED_DIR/n0_ch2_60fps.h265 60 $FFMPEG_H265" ;;
    esac
}

# H.264 → H.265：用 Mac 的硬件编码器；-bf 0 不要 B 帧（IPC 一般没有）；-g 2 秒一个 IDR
makeH265File() {
    local inputPath=$1 fps=$2 outputPath=$3
    [ -f "$outputPath" ] && return 0
    mkdir -p "$GENERATED_DIR"
    echo "转 H.265：$inputPath → $outputPath"
    "$FFMPEG_H265" -hide_banner -loglevel error -y -r "$fps" -i "$inputPath" \
        -c:v hevc_videotoolbox -b:v 4M -bf 0 -g $((fps * 2)) -f hevc "$outputPath" || { rm -f "$outputPath"; return 1; }
}

isRunning() {
    local pidFile=$1
    [ -f "$pidFile" ] && kill -0 "$(cat "$pidFile")" 2>/dev/null
}

startSrs() {
    if isRunning "$STATE_DIR/srs.pid"; then
        return 0
    fi
    [ -x "$SRS_DIR/objs/srs" ] || { echo "先编译 SRS：cd $SRS_DIR && ./configure && make" >&2; return 1; }
    (cd "$SRS_DIR" && nohup ./objs/srs -c conf/rtsp.conf > "$STATE_DIR/srs.log" 2>&1 & echo $! > "$STATE_DIR/srs.pid")
    # 等 RTMP 端口能连上，最多 10 秒
    for _ in $(seq 1 20); do
        nc -z 127.0.0.1 1935 2>/dev/null && { echo "SRS 起来了（日志 $STATE_DIR/srs.log）"; return 0; }
        sleep 0.5
    done
    echo "SRS 10 秒内没起来，看 $STATE_DIR/srs.log" >&2
    return 1
}

startChannel() {
    local channelIndex=$1
    local pidFile=$STATE_DIR/ch$channelIndex.pid
    isRunning "$pidFile" && { echo "ch$channelIndex 已经在推"; return 0; }
    read -r inputPath fps ffmpegPath <<< "$(describeChannel "$channelIndex")"
    [ -f "$inputPath" ] || { echo "ch$channelIndex 的输入文件不存在：$inputPath" >&2; return 1; }
    # -re：按帧率实时推；-stream_loop -1：无限循环；-r 放在 -i 前面：裸流没有时间戳，按这个帧率造
    nohup "$ffmpegPath" -hide_banner -loglevel warning -re -stream_loop -1 -r "$fps" -i "$inputPath" \
        -c copy -f flv "rtmp://127.0.0.1/live/ch$channelIndex" > "$STATE_DIR/ch$channelIndex.log" 2>&1 &
    echo $! > "$pidFile"
    echo "ch$channelIndex 开始推：$inputPath（$fps fps）→ rtsp://127.0.0.1:8554/live/ch$channelIndex"
}

stopChannel() {
    local pidFile=$STATE_DIR/ch$1.pid
    if isRunning "$pidFile"; then
        kill "$(cat "$pidFile")"
        echo "ch$1 停了"
    fi
    rm -f "$pidFile"
}

mkdir -p "$STATE_DIR"
case $1 in
    start)
        makeH265File "$DATA_DIR/aaa.264" 30 "$GENERATED_DIR/aaa_30fps.h265" || exit 1
        makeH265File "$DATA_DIR/n0_ch2_60fps.h264" 60 "$GENERATED_DIR/n0_ch2_60fps.h265" || exit 1
        startSrs || exit 1
        for channelIndex in 0 1 2 3; do
            startChannel $channelIndex || exit 1
        done
        adb reverse tcp:8554 tcp:8554 >/dev/null || { echo "adb reverse 失败（板子连着吗？），Mac 上自己拉不受影响" >&2; }
        echo "板子上拉：rtsp://127.0.0.1:8554/live/ch0 ～ ch3"
        ;;
    stop)
        for channelIndex in 0 1 2 3; do
            stopChannel $channelIndex
        done
        if isRunning "$STATE_DIR/srs.pid"; then
            kill "$(cat "$STATE_DIR/srs.pid")"
            echo "SRS 停了"
        fi
        rm -f "$STATE_DIR/srs.pid"
        ;;
    stop-one)
        [ -n "$2" ] || { echo "用法：$0 stop-one <0～3>" >&2; exit 1; }
        echo "$(date '+%F %T') stop ch$2" >> "$STATE_DIR/chaos.log"
        stopChannel "$2"
        ;;
    start-one)
        [ -n "$2" ] || { echo "用法：$0 start-one <0～3>" >&2; exit 1; }
        echo "$(date '+%F %T') start ch$2" >> "$STATE_DIR/chaos.log"
        startChannel "$2"
        ;;
    status)
        isRunning "$STATE_DIR/srs.pid" && echo "SRS 在跑" || echo "SRS 没跑"
        for channelIndex in 0 1 2 3; do
            isRunning "$STATE_DIR/ch$channelIndex.pid" && echo "ch$channelIndex 在推" || echo "ch$channelIndex 没推"
        done
        ;;
    *)
        sed -n '2,10p' "$0"
        exit 1
        ;;
esac
