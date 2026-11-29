#!/bin/bash
# M3 测量：编 profile 版（-O2 -g -fno-omit-frame-pointer）→ 板子上起 NVR → 预热 → 测量 → 停 → 结果存到 profile_results/<标签>.txt
# 用法：./profile_on_board.sh <标签> [测量秒数，默认 30] [perf]
#   例：./profile_on_board.sh baseline_1；./profile_on_board.sh baseline_perf 30 perf
#   BOARD_EXTRA_ENV="N5_RKNN_ZERO_COPY=0" ./profile_on_board.sh copy_1     给板子上的程序加环境变量（对比实验用）
# 先 ./start_usb_rtsp_pushers.sh start（4 路推流），板子上 weston 要在跑
set -u
cd "$(dirname "$0")" || exit 1
LABEL=${1:?要给一个标签，例 baseline_1}
MEASURE_SECONDS=${2:-30}
PERF_ARG=${3:-}
WARMUP_SECONDS=${WARMUP_SECONDS:-40}  # 4 路连上（约 10 秒）+ 检测、预览稳定下来
ADB=${ADB:-adb}
[ -n "${ADB_SERIAL:-}" ] && ADB="$ADB -s $ADB_SERIAL"
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
mkdir -p profile_results

if [ ! -f build-profile/build.ninja ]; then
    "$CMAKE" -S . -B build-profile -G Ninja -DN5_PROFILE=ON \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake >/dev/null || exit 1
fi
"$CMAKE" --build build-profile --target n5_mini_nvr >/dev/null || exit 1
$ADB shell "mkdir -p /tmp/CLion/run /userdata/n5/configs; killall n5_mini_nvr 2>/dev/null; rm -rf /tmp/n5_rec; mkdir -p /tmp/n5_rec" < /dev/null
$ADB push build-profile/n5_mini_nvr /tmp/CLion/run/ >/dev/null && $ADB push configs/. /userdata/n5/configs/ >/dev/null && \
    $ADB push scripts/measure_on_board.sh /tmp/CLion/run/ >/dev/null || exit 1
# setsid + nohup：程序不挂在这次 adb shell 上（adb 断开也不会把它带走）。
# 末尾的 sleep 1 不能省：命令以 & 结尾时 adb shell 马上退出，后台进程还没跑起来就被一起收掉（2026-11-29 实测：连日志文件都没生成）
$ADB shell ". /etc/profile; cd /tmp/CLion/run; XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland ${BOARD_EXTRA_ENV:-} \
    setsid nohup ./n5_mini_nvr run /userdata/n5/configs/nvr_usb.conf > /tmp/n5_profile_run.log 2>&1 & sleep 1" < /dev/null
echo "[$LABEL] 预热 $WARMUP_SECONDS 秒（额外环境变量：${BOARD_EXTRA_ENV:-无}）"
sleep "$WARMUP_SECONDS"
$ADB shell "sh /tmp/CLion/run/measure_on_board.sh $MEASURE_SECONDS $PERF_ARG" < /dev/null | tr -d '\r' | tee "profile_results/$LABEL.txt"
$ADB shell "killall -INT n5_mini_nvr; sleep 3; tail -5 /tmp/n5_profile_run.log" < /dev/null | sed 's/\x1b\[[0-9;]*m//g' | grep -E "NvrApp: ch|检测输入|ObjectDetector|事件结束" >> "profile_results/$LABEL.txt"
echo "[$LABEL] 结果：profile_results/$LABEL.txt"
