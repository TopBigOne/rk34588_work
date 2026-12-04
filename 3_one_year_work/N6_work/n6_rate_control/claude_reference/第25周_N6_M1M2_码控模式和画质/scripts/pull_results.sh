#!/bin/sh
# 把板子上一组的结果拉回 Mac 的 results/<组名>/
# 用法：
#   scripts/pull_results.sh m1         拉结果（.h264、每帧 .csv、summary.csv、quality.csv）
#   scripts/pull_results.sh raw        拉两段原始素材到 results/raw/（约 1.9 GB，QUALITY_ON=mac 时才需要）
# QUALITY_ON=mac 时，拉完结果顺便在 Mac 上算 PSNR / SSIM（要先拉过 raw）
set -u

GROUP=${1:?用法：$0 <组名>|raw}
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
PROJECT_DIR=$(dirname "$SCRIPT_DIR")
LOCAL_RESULTS_DIR=${LOCAL_RESULTS_DIR:-$PROJECT_DIR/results}
BOARD_DIR=/userdata/n6
MAC_FFMPEG=${MAC_FFMPEG:-/usr/local/ffmpeg/4.4/bin/ffmpeg}

ADB=${ADB:-adb}
if [ -n "${ADB_SERIAL:-}" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

if [ "$GROUP" = raw ]; then
    mkdir -p "$LOCAL_RESULTS_DIR/raw"
    for materialName in static motion; do
        $ADB pull "$BOARD_DIR/${materialName}_1080p.nv12" "$LOCAL_RESULTS_DIR/raw/" || exit 1
    done
    ls -l "$LOCAL_RESULTS_DIR/raw"
    exit 0
fi

rm -rf "${LOCAL_RESULTS_DIR:?}/$GROUP"
mkdir -p "$LOCAL_RESULTS_DIR"
$ADB pull "$BOARD_DIR/results/$GROUP" "$LOCAL_RESULTS_DIR/" || exit 1
ls -l "$LOCAL_RESULTS_DIR/$GROUP"

if [ "${QUALITY_ON:-board}" = mac ]; then
    if [ ! -f "$LOCAL_RESULTS_DIR/raw/static_1080p.nv12" ]; then
        echo "要在 Mac 上算 PSNR，先 $0 raw" >&2
        exit 1
    fi
    FFMPEG="$MAC_FFMPEG" sh "$SCRIPT_DIR/quality_of_results.sh" "$LOCAL_RESULTS_DIR/$GROUP" "$LOCAL_RESULTS_DIR/raw"
fi
