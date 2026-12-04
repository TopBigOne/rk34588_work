#!/bin/bash
# 手机上自动录一段 .h264，拉回 Mac 分析：编译 → 装 APK → 授相机权限 → am start 自动录 → pull → ffprobe。
# 用法：PHONE_SERIAL=<adb devices 里手机那一行> scripts/record_on_phone.sh [cbr|vbr|both] [秒数，默认 30]
# 板子和手机同时插着时必须给 PHONE_SERIAL，否则 adb 报 more than one device
set -u
cd "$(dirname "$0")/.." || exit 1
MODES=${1:-both}
SECONDS_TO_RECORD=${2:-30}
PACKAGE=com.tone.n14ipc
GRADLE=/Users/dev/.gradle/wrapper/dists/gradle-9.3.1-bin/23ovyewtku6u96viwx3xl3oks/gradle-9.3.1/bin/gradle
FF=/usr/local/ffmpeg/4.4/bin
OUT_DIR=${OUT_DIR:-/tmp/n14_m1}
ADB="adb${PHONE_SERIAL:+ -s $PHONE_SERIAL}"
mkdir -p "$OUT_DIR"

$ADB get-state >/dev/null 2>&1 || { echo "adb 找不到手机（PHONE_SERIAL=${PHONE_SERIAL:-没设}）" >&2; exit 1; }
echo "=== 手机：$($ADB shell getprop ro.product.model | tr -d '\r')，Android $($ADB shell getprop ro.build.version.release | tr -d '\r')"
"$GRADLE" --console=plain -q assembleDebug || exit 1
$ADB install -r -g app/build/outputs/apk/debug/app-debug.apk >/dev/null || exit 1 # -g：安装时直接授予运行时权限

# 分析一个 .h264：帧数、I 帧间隔、平均码率、最大 1 秒码率（每 30 帧算一秒，按帧数切，不依赖裸流里没有的时间戳）
analyze() {
    local file=$1
    echo "--- $(basename "${file}")：$("$FF/ffprobe" -v error -count_frames -show_entries stream=codec_name,profile,width,height,nb_read_frames -of csv=p=0 "${file}")"
    echo "    开头 4 字节：$(xxd -p -l 5 "${file}")（00000001 67 = Annex-B，SPS 在最前面）"
    "$FF/ffprobe" -v error -select_streams v -show_entries packet=size,flags -of csv=p=0 "${file}" | awk -F, -v fps=30 '
        { bytes += $1; secondBytes += $1; frameIndex++
          if ($2 ~ /K/) { if (lastKeyIndex > 0) { gopSum += frameIndex - lastKeyIndex; gopCount++ } lastKeyIndex = frameIndex }
          if (frameIndex % fps == 0) { kbps = secondBytes * 8 / 1000; if (kbps > maxKbps) maxKbps = kbps; secondBytes = 0 } }
        END { printf "    平均 %.0f kbps，最大 1 秒 %.0f kbps，I 帧间隔平均 %.1f 帧\n", bytes * 8 / 1000 / (frameIndex / fps), maxKbps, gopCount ? gopSum / gopCount : 0 }'
    echo "    解码报错 $("$FF/ffmpeg" -v error -i "${file}" -f null - 2>&1 | wc -l | tr -d ' ') 行"
}

for mode in cbr vbr; do
    [ "$MODES" = both ] || [ "$MODES" = "$mode" ] || continue
    echo "=== 录 ${mode}，${SECONDS_TO_RECORD} 秒"
    $ADB shell am force-stop "$PACKAGE"
    $ADB logcat -c
    $ADB shell am start -n "$PACKAGE/.MainActivity" --es autoAction "record_${mode}" --ei seconds "$SECONDS_TO_RECORD" >/dev/null
    sleep $((SECONDS_TO_RECORD + 6))
    $ADB logcat -d -s N14Status:I H264SurfaceEncoder:I | grep -E "编码器|录好了|出错|失败" | sed 's/^/    /'
    REMOTE_FILE=/sdcard/Android/data/$PACKAGE/files/n14_m1_${mode}.h264
    $ADB pull "$REMOTE_FILE" "$OUT_DIR/" >/dev/null && analyze "$OUT_DIR/n14_m1_${mode}.h264"
done
$ADB shell am force-stop "$PACKAGE"
