#!/bin/bash
# M3 在手机上一次跑完：录 MP4 → 拉回 ffprobe → 回放 + seek 自测 → 故障注入（录到一半被杀、编码器不支持的尺寸）。
# 用法：PHONE_SERIAL=<手机序列号> scripts/mp4_on_phone.sh [录制秒数，默认 20]
# 相机被别的 App 抢占那一项要人操作：录 MP4 时打开系统相机，看 logcat 里 N14Status 有没有“相机断开了”，App 不能崩
set -u
cd "$(dirname "$0")/.." || exit 1
SECONDS_TO_RECORD=${1:-20}
PACKAGE=com.tone.n14ipc
ACTIVITY=$PACKAGE/.MainActivity
REMOTE_MP4=/sdcard/Android/data/$PACKAGE/files/n14_m3.mp4
GRADLE=/Users/dev/.gradle/wrapper/dists/gradle-9.3.1-bin/23ovyewtku6u96viwx3xl3oks/gradle-9.3.1/bin/gradle
FF=/usr/local/ffmpeg/4.4/bin
OUT_DIR=${OUT_DIR:-/tmp/n14_m3}
ADB="adb${PHONE_SERIAL:+ -s $PHONE_SERIAL}"
mkdir -p "$OUT_DIR"
status_log() { $ADB logcat -d -s N14Status:I Mp4MuxerSink:I | grep -vE "帧 [0-9]+（" | sed 's/^/    /' | tail -"${1:-8}"; }

$ADB get-state >/dev/null 2>&1 || { echo "adb 找不到手机（PHONE_SERIAL=${PHONE_SERIAL:-没设}）" >&2; exit 1; }
"$GRADLE" --console=plain -q assembleDebug || exit 1
$ADB install -r -g app/build/outputs/apk/debug/app-debug.apk >/dev/null || exit 1

echo "=== 1. 录 MP4 ${SECONDS_TO_RECORD} 秒"
$ADB shell am force-stop "$PACKAGE"; $ADB logcat -c
$ADB shell am start -n "$ACTIVITY" --es autoAction record_mp4 --ei seconds "$SECONDS_TO_RECORD" >/dev/null
sleep $((SECONDS_TO_RECORD + 6))
status_log 3
$ADB pull "$REMOTE_MP4" "$OUT_DIR/n14_m3.mp4" >/dev/null
echo "    $("$FF/ffprobe" -v error -show_entries format=duration:stream=codec_name,width,height,nb_frames -of csv=p=0 "$OUT_DIR/n14_m3.mp4" | tr '\n' ' ')"
echo "    前 5 个包（pts_time,flags）：$("$FF/ffprobe" -v error -select_streams v -show_entries packet=pts_time,flags -of csv=p=0 "$OUT_DIR/n14_m3.mp4" | head -5 | tr '\n' ' ')"
echo "    顶层 box：$(python3 -c "
import struct,sys
data=open(sys.argv[1],'rb').read(); offset=0; names=[]
while offset+8<=len(data):
    size,name=struct.unpack('>I4s',data[offset:offset+8]); names.append(name.decode('latin1'))
    if size<8: break
    offset+=size
print(' '.join(names))" "$OUT_DIR/n14_m3.mp4")（moov 在 mdat 后面 = 普通 MP4，stop 时才写索引）"
echo "    解码报错 $("$FF/ffmpeg" -v error -i "$OUT_DIR/n14_m3.mp4" -f null - 2>&1 | wc -l | tr -d ' ') 行"

echo "=== 2. 回放 + seek 自测（放 3 秒 → 跳到一半 → 跳回 1 秒）"
$ADB shell am force-stop "$PACKAGE"; $ADB logcat -c
$ADB shell am start -n "$ACTIVITY" --es autoAction play_mp4 --ei seconds 10 >/dev/null
sleep 12
status_log 6

echo "=== 3. 故障注入：录到一半 force-stop，MP4 还能不能播"
$ADB shell am force-stop "$PACKAGE"; $ADB logcat -c
$ADB shell am start -n "$ACTIVITY" --es autoAction record_mp4 --ei seconds 60 >/dev/null
sleep 8
$ADB shell am force-stop "$PACKAGE"
$ADB pull "$REMOTE_MP4" "$OUT_DIR/n14_m3_killed.mp4" >/dev/null
echo "    文件 $(stat -f %z "$OUT_DIR/n14_m3_killed.mp4") 字节；ffprobe：$("$FF/ffprobe" -v error -show_entries format=duration -of csv=p=0 "$OUT_DIR/n14_m3_killed.mp4" 2>&1 | head -1)"

echo "=== 4. 故障注入：编码器不支持的尺寸 8192x8192，App 要报错、不能崩"
$ADB shell am force-stop "$PACKAGE"; $ADB logcat -c
$ADB shell am start -n "$ACTIVITY" --es autoAction record_mp4 --ei seconds 3 --ei encodeWidth 8192 --ei encodeHeight 8192 >/dev/null
sleep 7
status_log 3
echo "    进程还在吗：$($ADB shell pidof "$PACKAGE" | tr -d '\r' | sed 's/^$/不在（崩了？看 adb logcat -b crash）/')"
$ADB shell am force-stop "$PACKAGE"
