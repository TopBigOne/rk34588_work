#!/bin/sh
# 在板子上跑：对正在运行的 n5_mini_nvr 采集一段时间的资源占用（M3 基线 / 对比用）。
# 用法：sh measure_on_board.sh <秒数> [perf]      加 perf 时再跑一次 perf record -g（会让 CPU 略升，数字单独看）
# 输出：总 CPU（%，单核 = 100）、每个线程的 CPU、VmRSS、线程数、fd 数、RGA / NPU 负载（每 2 秒采一次取平均）、MPP 解码核每秒任务数
SECONDS_TO_MEASURE=${1:-30}
PID=$(pidof n5_mini_nvr)
[ -n "$PID" ] || { echo "n5_mini_nvr 没在跑"; exit 1; }
TICKS_PER_SECOND=$(getconf CLK_TCK)

# 每个线程：线程号 名字 累计 CPU 时间（utime + stime，单位 tick）。stat 第 2 个字段是 (名字)，名字里可能有空格，用 ) 切
snapshotThreads() {
    for statFile in /proc/$PID/task/*/stat; do
        threadId=${statFile#/proc/$PID/task/}; threadId=${threadId%/stat}
        statLine=$(cat "$statFile" 2>/dev/null) || continue
        threadName=$(echo "$statLine" | sed 's/^[0-9]* (\(.*\)) .*/\1/' | tr ' ' '_')
        cpuTicks=$(echo "$statLine" | sed 's/.*) //' | awk '{print $12 + $13}')
        echo "$threadId $threadName $cpuTicks"
    done
}
snapshotMppTasks() {
    for taskFile in /proc/mpp_service/*/task_count; do
        coreName=${taskFile#/proc/mpp_service/}; coreName=${coreName%/task_count}
        echo "$coreName $(cat "$taskFile")"
    done
}

snapshotThreads > /tmp/n5_threads_before.txt
snapshotMppTasks > /tmp/n5_mpp_before.txt
processTicksBefore=$(sed 's/.*) //' /proc/$PID/stat | awk '{print $12 + $13}')
rgaLoadSum=0; npuLoadSum=0; sampleCount=0
elapsedSeconds=0
while [ $elapsedSeconds -lt "$SECONDS_TO_MEASURE" ]; do
    sleep 2
    elapsedSeconds=$((elapsedSeconds + 2))
    # RGA：3 个调度器的 load 加起来（每个 0～100）；NPU：3 个核加起来
    rgaLoad=$(grep -o "load = [0-9]*" /sys/kernel/debug/rkrga/load | awk '{sum += $3} END {print sum + 0}')
    npuLoad=$(grep -o "[0-9]*%" /sys/kernel/debug/rknpu/load | tr -d '%' | awk '{sum += $1} END {print sum + 0}')
    rgaLoadSum=$((rgaLoadSum + rgaLoad)); npuLoadSum=$((npuLoadSum + npuLoad)); sampleCount=$((sampleCount + 1))
done
processTicksAfter=$(sed 's/.*) //' /proc/$PID/stat | awk '{print $12 + $13}')
snapshotThreads > /tmp/n5_threads_after.txt
snapshotMppTasks > /tmp/n5_mpp_after.txt

echo "=== 测了 ${SECONDS_TO_MEASURE} 秒（pid ${PID}）"
echo "总 CPU：$(awk -v ticks=$((processTicksAfter - processTicksBefore)) -v seconds="$SECONDS_TO_MEASURE" -v hz="$TICKS_PER_SECOND" 'BEGIN {printf "%.1f%%", ticks * 100 / seconds / hz}')（单核 = 100%）"
grep -E "VmRSS|Threads" /proc/$PID/status | tr -s '\t ' ' '
echo "fd 数：$(ls /proc/$PID/fd | wc -l)"
echo "RGA 负载（3 个调度器合计）：$((rgaLoadSum / sampleCount))%；NPU 负载（3 个核合计）：$((npuLoadSum / sampleCount))%"
echo "MPP 每秒任务数（只列有变化的核）："
awk 'NR == FNR {before[$1] = $2; next} ($2 - before[$1]) > 0 {printf "  %-14s %.1f/s\n", $1, ($2 - before[$1]) / '"$SECONDS_TO_MEASURE"'}' /tmp/n5_mpp_before.txt /tmp/n5_mpp_after.txt
echo "各线程 CPU（≥ 0.5%，按名字合并，单核 = 100%）："
awk 'NR == FNR {before[$1] = $3; next} {delta[$2] += $3 - before[$1]} END {for (name in delta) printf "%s %.1f\n", name, delta[name] * 100 / '"$SECONDS_TO_MEASURE"' / '"$TICKS_PER_SECOND"'}' \
    /tmp/n5_threads_before.txt /tmp/n5_threads_after.txt | sort -k2 -nr | awk '$2 >= 0.5 {printf "  %-16s %5.1f%%\n", $1, $2}'

if [ "${2:-}" = perf ]; then
    echo "=== perf record -g 20 秒"
    perf record -g -F 499 -p "$PID" -o /tmp/n5_perf.data -- sleep 20 > /dev/null 2>&1
    echo "--- 热点（按符号，自身占比 self）"
    perf report -i /tmp/n5_perf.data --stdio --no-children --sort sym 2>/dev/null | grep -E "^ +[0-9]" | head -15
    echo "--- 热点（按线程 + 共享库）"
    perf report -i /tmp/n5_perf.data --stdio --no-children --sort comm,dso 2>/dev/null | grep -E "^ +[0-9]" | head -15
fi
