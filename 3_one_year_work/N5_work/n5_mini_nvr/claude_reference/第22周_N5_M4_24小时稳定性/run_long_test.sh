#!/bin/bash
# M4 长时间运行：start → （跑几个小时 / 24 小时）→ stop → collect
# 用法：./run_long_test.sh start <总小时数> [asan]   起 NVR（脱离 adb）+ 板上 monitor + Mac 上 chaos（后台）
#       ./run_long_test.sh stop                      停 chaos、让 NVR 按顺序退出（ASan 版会在这时打印泄漏报告）
#       ./run_long_test.sh collect [结果目录]          拉回 monitor.csv、record_index.db、程序日志，画曲线、对空档
#   短测试：CHAOS_MIN=120 CHAOS_MAX=300 MONITOR_INTERVAL=10 ./run_long_test.sh start 0.25
#   故障注入（慢泄漏）：BOARD_EXTRA_ENV="N5_FAULT_LEAK_BYTES=4096" ./run_long_test.sh start 1
# 先 ./start_usb_rtsp_pushers.sh start；录像写 /tmp/n5_rec（nvr_usb.conf，内存盘，总量限 1500 MB）
set -u
cd "$(dirname "$0")" || exit 1
ADB=${ADB:-adb}
[ -n "${ADB_SERIAL:-}" ] && ADB="$ADB -s $ADB_SERIAL"
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
STATE_DIR=/tmp/n5_long_test
TOOLCHAIN_LIB=/Users/dev/rk-toolchain/atk-dlrk3588-toolchain/aarch64-buildroot-linux-gnu/lib64
mkdir -p "$STATE_DIR"

case ${1:-} in
start)
    TOTAL_HOURS=${2:?要给总小时数}
    BUILD_VARIANT=${3:-release}
    BUILD_DIR=build-long-$BUILD_VARIANT
    EXTRA_CMAKE_ARGS="-DN5_PROFILE=ON"   # -O2 -g：和 M3 测的是同一种编译
    [ "$BUILD_VARIANT" = asan ] && EXTRA_CMAKE_ARGS="-DN5_ASAN=ON"
    if [ ! -f "$BUILD_DIR/build.ninja" ]; then
        "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja $EXTRA_CMAKE_ARGS \
            -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
            -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake > /dev/null || exit 1
    fi
    "$CMAKE" --build "$BUILD_DIR" --target n5_mini_nvr > /dev/null || exit 1
    $ADB shell "killall n5_mini_nvr 2>/dev/null; mkdir -p /tmp/CLion/run /userdata/n5/configs /userdata/n5/asan; rm -rf /tmp/n5_rec /tmp/n5_monitor.csv; mkdir -p /tmp/n5_rec" < /dev/null
    $ADB push "$BUILD_DIR/n5_mini_nvr" /tmp/CLion/run/ > /dev/null && $ADB push configs/. /userdata/n5/configs/ > /dev/null && \
        $ADB push scripts/monitor_on_board.sh /tmp/CLion/run/ > /dev/null || exit 1
    BOARD_ENV="XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland ${BOARD_EXTRA_ENV:-}"
    if [ "$BUILD_VARIANT" = asan ]; then
        $ADB push "$TOOLCHAIN_LIB/libasan.so.6.0.0" /userdata/n5/asan/libasan.so.6 > /dev/null || exit 1
        # detect_leaks=1：退出时报告泄漏；第三方库（Mali、Qt、MPP）自己的泄漏多，先看报告里有没有我们自己的源文件
        BOARD_ENV="$BOARD_ENV ASAN_OPTIONS=detect_leaks=1:log_path=/tmp/n5_asan"
    fi
    # setsid nohup + 末尾 sleep 1：程序脱离 adb（见 M3 的 profile_on_board.sh 注释）
    $ADB shell ". /etc/profile; cd /tmp/CLion/run; ulimit -c unlimited; $BOARD_ENV setsid nohup ./n5_mini_nvr run \
        /userdata/n5/configs/nvr_usb.conf > /tmp/n5_long_run.log 2>&1 & sleep 1" < /dev/null
    sleep 15
    $ADB shell "setsid nohup sh /tmp/CLion/run/monitor_on_board.sh /tmp/n5_monitor.csv ${MONITOR_INTERVAL:-60} > /dev/null 2>&1 & sleep 1" < /dev/null
    TOTAL_SECONDS=$(awk -v hours="$TOTAL_HOURS" 'BEGIN {printf "%d", hours * 3600}')
    rm -f "$STATE_DIR/chaos.csv"
    nohup ./chaos.sh "$STATE_DIR/chaos.csv" "$TOTAL_SECONDS" "${CHAOS_MIN:-600}" "${CHAOS_MAX:-1800}" > "$STATE_DIR/chaos.out" 2>&1 &
    echo $! > "$STATE_DIR/chaos.pid"
    echo "已开始：${TOTAL_HOURS} 小时（${BUILD_VARIANT}），板上程序 pid $($ADB shell pidof n5_mini_nvr < /dev/null | tr -d '\r')；${TOTAL_HOURS} 小时后 ./run_long_test.sh stop"
    ;;
stop)
    [ -f "$STATE_DIR/chaos.pid" ] && kill "$(cat "$STATE_DIR/chaos.pid")" 2>/dev/null
    rm -f "$STATE_DIR/chaos.pid"
    $ADB shell "killall -INT n5_mini_nvr; sleep 8; pidof n5_mini_nvr || echo 已退出" < /dev/null
    ;;
collect)
    RESULT_DIR=${2:-long_test_results/$(date +%Y%m%d_%H%M)}
    mkdir -p "$RESULT_DIR"
    $ADB pull /tmp/n5_monitor.csv "$RESULT_DIR/monitor.csv" > /dev/null
    $ADB pull /tmp/n5_rec/record_index.db "$RESULT_DIR/record_index.db" > /dev/null
    $ADB shell "sed 's/\x1b\[[0-9;]*m//g' /tmp/n5_long_run.log" < /dev/null > "$RESULT_DIR/n5_run.log"
    $ADB shell "cat /tmp/n5_asan.* 2>/dev/null" < /dev/null > "$RESULT_DIR/asan_report.txt"
    cp "$STATE_DIR/chaos.csv" "$RESULT_DIR/" 2>/dev/null
    python3 plot_monitor_csv.py "$RESULT_DIR" | tee "$RESULT_DIR/summary.txt"
    echo "崩溃 / 错误：$(grep -cE " E |Segmentation|Aborted" "$RESULT_DIR/n5_run.log") 行；结果在 ${RESULT_DIR}（rss.svg、threads.svg、fds.svg）"
    ;;
*) sed -n '2,9p' "$0"; exit 1 ;;
esac
