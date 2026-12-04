#!/bin/sh
# 不用网线也能验证的板上自测：发送端 n12_webrtc 和测试接收端 n12_test_receiver 都在板子上跑，
# 信令走板子本机 ws://127.0.0.1:8000，媒体走板子的回环地址。证明库、DTLS、SCTP 在板子上能跑，
# 但不能代替“和 Mac 上的 Chrome 连通”（那个要网线）。
# 用法：./test_on_board_loopback.sh m1
#       ./test_on_board_loopback.sh m2 camera [--no-pli-idr] [--baseline]   收到的码流拉回 Mac 用 ffprobe 查
#       ./test_on_board_loopback.sh m2 file /userdata/av/aaa.264
#       ./test_on_board_loopback.sh m3 camera --drop-percent 5      只测 WebRTC 丢包 + NACK，不推 RTMP：
#         板子 adbd 不支持 adb reverse（推不到 Mac 的 SRS），板子 FFmpeg 的 RTMP 是 librtmp、不支持 -listen（板子上起不了临时服务），
#         所以 RTMP / RTSP 那段只能插网线后用 run_on_board_with_mac.sh m3 测；推流代码本身在 Mac 上用 test_on_mac.sh 测过
#       （先跑过一次 run_on_board_with_mac.sh 把程序推上去）
REMOTE_DIR=/tmp/CLion/run
ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
MILESTONE=${1:-m1}
shift
SECONDS_TO_RUN=${SECONDS_TO_RUN:-6}

case "$MILESTONE" in
    m1) SENDER_ARGS="m1 ws $((SECONDS_TO_RUN + 2))"; RECEIVER_CHECK="--min-pongs 5" ;;
    m2) SENDER_ARGS="m2 --seconds $((SECONDS_TO_RUN + 4))"
        RECEIVER_CHECK="--min-frames 60 --output /tmp/n12_recv.h264 --pli-interval-ms ${PLI_INTERVAL_MS:-3000}" ;;
    m3) SENDER_ARGS="m3 --seconds $((SECONDS_TO_RUN + 4))"
        RECEIVER_CHECK="--min-frames 60 --output /tmp/n12_recv.h264" ;;
    *) echo "用法：$0 m1 | m2 camera|file [参数] | m3 camera|file [参数]" >&2; exit 1 ;;
esac

$ADB shell "export N12_ICE_BIND_ADDRESS=127.0.0.1; pkill n12_webrtc; NO_COLOR=1 $REMOTE_DIR/n12_webrtc $SENDER_ARGS $* > /tmp/n12_sender.log 2>&1 &
sleep ${SENDER_START_SECONDS:-3}
NO_COLOR=1 $REMOTE_DIR/n12_test_receiver --url ws://127.0.0.1:8000 --seconds $SECONDS_TO_RUN $RECEIVER_CHECK $RECEIVER_EXTRA
RECEIVER_EXIT=\$?
sleep 3
echo '--- 发送端日志'; cat /tmp/n12_sender.log
echo \"--- 接收端退出码 \$RECEIVER_EXIT\"; exit \$RECEIVER_EXIT" < /dev/null
RET=$?
if [ "$MILESTONE" = "m2" ] || [ "$MILESTONE" = "m3" ]; then
    OUTPUT=${TMPDIR:-/tmp}/n12_recv.h264
    $ADB pull /tmp/n12_recv.h264 "$OUTPUT" >/dev/null && echo "--- 收到的码流：$OUTPUT" &&
        /usr/local/ffmpeg/4.4/bin/ffprobe -v error -count_frames -show_entries stream=codec_name,profile,width,height,nb_read_frames -of csv=p=0 "$OUTPUT"
fi
exit $RET
