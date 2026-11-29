#!/bin/bash
# 在 Mac 上跑：随机断一路推流再恢复，模拟摄像头掉线。每次记 板子时间（毫秒）到 CSV，和录像空档对照。
# 用法：./chaos.sh <日志 CSV> <总时长秒数> [两次之间最短秒数，默认 600] [最长，默认 1800] [断开最短秒数，默认 5] [最长，默认 60]
# 列：channel,stop_board_ms,start_board_ms
set -u
cd "$(dirname "$0")" || exit 1
LOG_PATH=${1:?要给日志路径}
TOTAL_SECONDS=${2:?要给总时长}
MIN_INTERVAL=${3:-600}; MAX_INTERVAL=${4:-1800}; MIN_DOWN=${5:-5}; MAX_DOWN=${6:-60}
ADB=${ADB:-adb}
[ -n "${ADB_SERIAL:-}" ] && ADB="$ADB -s $ADB_SERIAL"
boardNowMs() { echo $(( $($ADB shell 'date +%s' < /dev/null | tr -d '\r') * 1000 )); }
randomBetween() { echo $(( $1 + RANDOM % ($2 - $1 + 1) )); }
[ -f "$LOG_PATH" ] || echo "channel,stop_board_ms,start_board_ms" > "$LOG_PATH"
endTime=$(( $(date +%s) + TOTAL_SECONDS ))
while true; do
    sleep "$(randomBetween "$MIN_INTERVAL" "$MAX_INTERVAL")"
    [ "$(date +%s)" -lt "$endTime" ] || break
    channelIndex=$(randomBetween 0 3)
    downSeconds=$(randomBetween "$MIN_DOWN" "$MAX_DOWN")
    stopMs=$(boardNowMs)
    ./start_usb_rtsp_pushers.sh stop-one "$channelIndex" > /dev/null
    sleep "$downSeconds"
    ./start_usb_rtsp_pushers.sh start-one "$channelIndex" > /dev/null
    echo "$channelIndex,$stopMs,$(boardNowMs)" >> "$LOG_PATH"
done
