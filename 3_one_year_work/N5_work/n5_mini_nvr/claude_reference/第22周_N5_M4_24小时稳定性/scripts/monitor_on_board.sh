#!/bin/sh
# 在板子上后台跑：每 INTERVAL 秒给 n5_mini_nvr 记一行 CSV，程序退出就停。
# 用法：sh monitor_on_board.sh <CSV 路径> [间隔秒数，默认 60] [录像根目录，默认 /tmp/n5_rec]
# 列：板子时间（秒）, VmRSS（kB）, 线程数, fd 数, 录像盘剩余（MB）, 这段时间的平均 CPU（%，单核 = 100）
CSV_PATH=${1:?要给 CSV 路径}
INTERVAL_SECONDS=${2:-60}
RECORD_ROOT=${3:-/tmp/n5_rec}
TICKS_PER_SECOND=$(getconf CLK_TCK)
PID=$(pidof n5_mini_nvr)
[ -n "$PID" ] || { echo "n5_mini_nvr 没在跑" >&2; exit 1; }
[ -f "$CSV_PATH" ] || echo "time_s,vmrss_kb,threads,fds,disk_free_mb,cpu_percent" > "$CSV_PATH"
lastTicks=$(sed 's/.*) //' /proc/$PID/stat | awk '{print $12 + $13}')
while kill -0 "$PID" 2>/dev/null; do
    sleep "$INTERVAL_SECONDS"
    [ -d /proc/$PID ] || break
    ticks=$(sed 's/.*) //' /proc/$PID/stat | awk '{print $12 + $13}')
    rssKb=$(awk '/VmRSS/ {print $2}' /proc/$PID/status)
    threadCount=$(awk '/Threads/ {print $2}' /proc/$PID/status)
    fdCount=$(ls /proc/$PID/fd | wc -l)
    freeMb=$(df -m "$RECORD_ROOT" | awk 'NR == 2 {print $4}')
    cpuPercent=$(awk -v ticks=$((ticks - lastTicks)) -v seconds="$INTERVAL_SECONDS" -v hz="$TICKS_PER_SECOND" 'BEGIN {printf "%.1f", ticks * 100 / seconds / hz}')
    echo "$(date +%s),$rssKb,$threadCount,$fdCount,$freeMb,$cpuPercent" >> "$CSV_PATH"
    lastTicks=$ticks
done
