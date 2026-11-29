#!/bin/bash
# 手机推流到 Mac 的 SRS，Mac 上当 NVR 拉 RTSP 检查：装 APK → adb reverse tcp:1935 → am start 自动推 → ffprobe / ffmpeg 拉 RTSP。
# 用法：PHONE_SERIAL=<手机序列号> scripts/push_on_phone.sh [推流秒数，默认 60]
#   先在 Mac 上起 SRS（N12 第 32 周 tools/start_srs_on_mac.sh）。
#   默认经 USB（adb reverse，手机推 rtmp://127.0.0.1:1935/live/phone）；
#   走 Wi-Fi：RTMP_URL=rtmp://<Mac IP>:1935/live/phone scripts/push_on_phone.sh（手机和 Mac 同一个 Wi-Fi）
#   延迟要人看：Mac 上 ffplay -fflags nobuffer -flags low_delay -framedrop -rtsp_transport tcp rtsp://127.0.0.1:8554/live/phone，
#   手机对着 N12 的 tools/latency_timer.html 拍
set -u
cd "$(dirname "$0")/.." || exit 1
SECONDS_TO_PUSH=${1:-60}
PACKAGE=com.tone.n14ipc
GRADLE=/Users/dev/.gradle/wrapper/dists/gradle-9.3.1-bin/23ovyewtku6u96viwx3xl3oks/gradle-9.3.1/bin/gradle
FF=/usr/local/ffmpeg/4.4/bin
OUT_DIR=${OUT_DIR:-/tmp/n14_m2}
ADB="adb${PHONE_SERIAL:+ -s $PHONE_SERIAL}"
mkdir -p "$OUT_DIR"

$ADB get-state >/dev/null 2>&1 || { echo "adb 找不到手机（PHONE_SERIAL=${PHONE_SERIAL:-没设}）" >&2; exit 1; }
lsof -nP -iTCP:1935 -sTCP:LISTEN >/dev/null 2>&1 || { echo "Mac 上 1935 没人听：先起 SRS" >&2; exit 1; }
"$GRADLE" --console=plain -q assembleDebug || exit 1
$ADB install -r -g app/build/outputs/apk/debug/app-debug.apk >/dev/null || exit 1
EXTRA_ARGS=""
if [ -n "${RTMP_URL:-}" ]; then
    EXTRA_ARGS="--es rtmpUrl ${RTMP_URL}"
else
    $ADB reverse tcp:1935 tcp:1935 >/dev/null || exit 1 # 手机连自己的 127.0.0.1:1935 → 经 USB 到 Mac 的 1935
fi
$ADB shell am force-stop "$PACKAGE"
$ADB logcat -c
$ADB shell am start -n "$PACKAGE/.MainActivity" --es autoAction push --ei seconds "$SECONDS_TO_PUSH" $EXTRA_ARGS >/dev/null
sleep 8
echo "=== Mac 当 NVR：拉 RTSP 10 秒"
"$FF/ffprobe" -v error -rtsp_transport tcp -show_entries stream=codec_name,profile,width,height -of csv=p=0 rtsp://127.0.0.1:8554/live/phone
perl -e 'alarm 30; exec @ARGV' "$FF/ffmpeg" -v error -rtsp_transport tcp -i rtsp://127.0.0.1:8554/live/phone -t 10 -c copy -y "$OUT_DIR/n14_m2_rtsp.mkv"
echo "    $("$FF/ffprobe" -v error -count_frames -show_entries stream=nb_read_frames -of csv=p=0 "$OUT_DIR/n14_m2_rtsp.mkv") 帧，解码报错 $("$FF/ffmpeg" -v error -i "$OUT_DIR/n14_m2_rtsp.mkv" -f null - 2>&1 | wc -l | tr -d ' ') 行"
$ADB logcat -d -s N14Status:I | grep -E "RTMP|编码器|帧 " | tail -5 | sed 's/^/    /'
