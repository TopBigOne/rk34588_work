#!/bin/sh
# M3：每个结果套成 MP4，seek 到第 SEEK_SECONDS 秒解 1 帧，记“要解几帧”和耗时，写 seek.csv
# 用法：scripts/mac_seek_test.sh m3     （先 pull_results.sh m3）
# 环境变量：SEEK_SECONDS（默认 15）、REPEAT_COUNT（默认 5）、MAC_FFMPEG / MAC_FFPROBE
set -u

GROUP=${1:?用法：$0 <组名>}
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
PROJECT_DIR=$(dirname "$SCRIPT_DIR")
RESULT_DIR=${LOCAL_RESULTS_DIR:-$PROJECT_DIR/results}/$GROUP
FFMPEG=${MAC_FFMPEG:-/usr/local/ffmpeg/4.4/bin/ffmpeg}
FFPROBE=${MAC_FFPROBE:-/usr/local/ffmpeg/4.4/bin/ffprobe}
SEEK_SECONDS=${SEEK_SECONDS:-15}
REPEAT_COUNT=${REPEAT_COUNT:-5}
SEEK_PATH=$RESULT_DIR/seek.csv

# macOS 的 date 没有毫秒，用 perl 取
now_ms() {
    perl -MTime::HiRes=time -e 'printf "%.3f\n", time * 1000'
}

if [ ! -f "$RESULT_DIR/summary.csv" ]; then
    echo "没有 $RESULT_DIR/summary.csv，先 scripts/pull_results.sh $GROUP" >&2
    exit 1
fi

echo "runName,seekTargetFrameIndex,seekKeyFrameIndex,seekDecodeFrameCount,seekAverageMs" > "$SEEK_PATH"
tail -n +2 "$RESULT_DIR/summary.csv" | while IFS=, read -r runName encoderName inputName codecName restColumns; do
    if [ "$encoderName" = none ]; then
        continue
    fi
    fps=$(echo "$restColumns" | cut -d, -f6)
    streamPath=$RESULT_DIR/$runName.h264
    mp4Path=$RESULT_DIR/$runName.mp4
    streamFormat=h264
    if [ "$codecName" = h265 ]; then
        streamFormat=hevc
    fi

    # 第 1 步 裸流套 MP4（不重新编码）。裸流没有时间戳，按 fps 编
    "$FFMPEG" -nostdin -hide_banner -loglevel error -y -f "$streamFormat" -framerate "$fps" -i "$streamPath" \
        -c copy "$mp4Path" || continue

    # 第 2 步 要解几帧：目标帧之前（含）最近的 I 帧到目标帧。帧号按解码输出顺序数（MPP 没有 B 帧，和编码顺序一样）
    targetFrameIndex=$((SEEK_SECONDS * fps))
    keyFrameIndex=$("$FFPROBE" -v error -select_streams v -show_entries frame=key_frame -of csv=p=0 "$mp4Path" |
        awk -v target="$targetFrameIndex" 'NR - 1 <= target && $1 == 1 { lastKey = NR - 1 } END { print lastKey }')
    decodeFrameCount=$((targetFrameIndex - keyFrameIndex + 1))

    # 第 3 步 实测 seek：-ss 放在 -i 前面 = 先跳到前一个关键帧，再解到目标时间；解出 1 帧就停
    totalMs=0
    repeatIndex=0
    while [ "$repeatIndex" -lt "$REPEAT_COUNT" ]; do
        startMs=$(now_ms)
        "$FFMPEG" -nostdin -hide_banner -loglevel error -ss "$SEEK_SECONDS" -i "$mp4Path" -frames:v 1 -f null - ||
            break
        endMs=$(now_ms)
        totalMs=$(echo "$totalMs $startMs $endMs" | awk '{ printf "%.3f", $1 + $3 - $2 }')
        repeatIndex=$((repeatIndex + 1))
    done
    averageMs=$(echo "$totalMs $REPEAT_COUNT" | awk '{ printf "%.1f", $1 / $2 }')
    echo "$runName,$targetFrameIndex,$keyFrameIndex,$decodeFrameCount,$averageMs" >> "$SEEK_PATH"
    echo "${runName}：目标第 ${targetFrameIndex} 帧，从第 ${keyFrameIndex} 帧（I 帧）解起，要解 ${decodeFrameCount} 帧，平均 ${averageMs} ms"
done
echo "写好 ${SEEK_PATH}；再跑 python3 scripts/mac_report.py $GROUP"
