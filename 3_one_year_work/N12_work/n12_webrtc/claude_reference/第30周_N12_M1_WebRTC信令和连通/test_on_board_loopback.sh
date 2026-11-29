#!/bin/sh
# 不用网线也能验证的板上自测：发送端 n12_webrtc 和测试接收端 n12_test_receiver 都在板子上跑，
# 信令走板子本机 ws://127.0.0.1:8000，媒体走板子的回环地址。证明库、DTLS、SCTP 在板子上能跑，
# 但不能代替“和 Mac 上的 Chrome 连通”（那个要网线）。
# 用法：./test_on_board_loopback.sh m1            （先跑过一次 run_on_board_with_mac.sh 把程序推上去）
REMOTE_DIR=/tmp/CLion/run
ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
MILESTONE=${1:-m1}
shift
SECONDS_TO_RUN=${SECONDS_TO_RUN:-6}

case "$MILESTONE" in
    m1) SENDER_ARGS="m1 ws $((SECONDS_TO_RUN + 2))"; RECEIVER_CHECK="--min-pongs 5" ;;
    *) echo "用法：$0 m1" >&2; exit 1 ;;
esac

$ADB shell "export N12_ICE_BIND_ADDRESS=127.0.0.1; pkill n12_webrtc; NO_COLOR=1 $REMOTE_DIR/n12_webrtc $SENDER_ARGS $* > /tmp/n12_sender.log 2>&1 &
sleep 1
NO_COLOR=1 $REMOTE_DIR/n12_test_receiver --url ws://127.0.0.1:8000 --seconds $SECONDS_TO_RUN $RECEIVER_CHECK $RECEIVER_EXTRA
RECEIVER_EXIT=\$?
sleep 3
echo '--- 发送端日志'; cat /tmp/n12_sender.log
echo \"--- 接收端退出码 \$RECEIVER_EXIT\"; exit \$RECEIVER_EXIT" < /dev/null
