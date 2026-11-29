#!/bin/bash
# Mac 上的自测（不需要手机）：编译 APK → JVM 单测 → RtmpPushSink 在 JVM 里把 aaa.264 推 20 秒到本机 SRS，
# 同时用 ffmpeg 当 NVR 拉 RTMP 和 RTSP，检查拉到的码流。
# 用法：先另开终端跑 SRS：3_one_year_work/N12_work/n12_webrtc/claude_reference/第32周_N12_M3_延迟对比和弱网/tools/start_srs_on_mac.sh
#       再 ./test_on_mac.sh；没起 SRS 时只跑编译和单测
set -u
cd "$(dirname "$0")" || exit 1
GRADLE=/Users/dev/.gradle/wrapper/dists/gradle-9.3.1-bin/23ovyewtku6u96viwx3xl3oks/gradle-9.3.1/bin/gradle
FF=/usr/local/ffmpeg/4.4/bin
OUT=${OUT_DIR:-$(mktemp -d)}
mkdir -p "$OUT"
FAILED=0
check() { if eval "$2"; then echo "  通过：$1"; else echo "  失败：$1"; FAILED=1; fi; }
with_timeout() { local seconds=$1; shift; perl -e 'alarm shift; exec @ARGV' "$seconds" "$@"; }
test_counts() { /usr/bin/grep -ho 'tests="[0-9]*" skipped="[0-9]*" failures="[0-9]*" errors="[0-9]*"' app/build/test-results/testDebugUnitTest/*.xml | tr '\n' ' '; }

echo "=== 编译 APK + JVM 单测"
"$GRADLE" --console=plain -q assembleDebug testDebugUnitTest --rerun > "$OUT/gradle.log" 2>&1
check "编译和单测（$(test_counts)）" '[ $? -eq 0 ]'

STREAM=live/n14test
if lsof -nP -iTCP:1935 -sTCP:LISTEN >/dev/null 2>&1 && lsof -nP -iTCP:8554 -sTCP:LISTEN >/dev/null 2>&1; then
    echo "=== RtmpPushSink 推 20 秒到 SRS，ffmpeg 拉 RTMP / RTSP 各 6 秒"
    rm -f "$OUT/pull.flv" "$OUT/pull.mkv"
    "$GRADLE" --console=plain -q testDebugUnitTest --tests '*RtmpPushSinkTest*' --rerun \
        -Pn14RtmpTestUrl=rtmp://127.0.0.1:1935/$STREAM -Pn14PushSeconds=20 > "$OUT/push.log" 2>&1 &
    GRADLE_PID=$!
    # 等推流真的开始（SRS 上能拉到）再拉，否则拉流端先连上会因为没有这路流失败
    for waitIndex in $(seq 1 60); do
        "$FF/ffprobe" -v error -rw_timeout 1000000 -show_entries stream=codec_name -of csv=p=0 "rtmp://127.0.0.1:1935/$STREAM" 2>/dev/null | grep -q h264 && break
        sleep 0.5
    done
    with_timeout 20 "$FF/ffmpeg" -v error -i "rtmp://127.0.0.1:1935/$STREAM" -t 6 -c copy -y "$OUT/pull.flv" >/dev/null 2>&1 &
    with_timeout 20 "$FF/ffmpeg" -v error -rtsp_transport tcp -i "rtsp://127.0.0.1:8554/$STREAM" -t 6 -c copy -y "$OUT/pull.mkv" >/dev/null 2>&1 &
    wait $GRADLE_PID
    GRADLE_EXIT=$?
    wait
    RESULT_LINE=$(/usr/bin/grep -ho "RESULT[^<]*" app/build/test-results/testDebugUnitTest/TEST-com.tone.n14ipc.RtmpPushSinkTest.xml)
    check "推流测试通过（${RESULT_LINE}）" '[ $GRADLE_EXIT -eq 0 ] && [[ "$RESULT_LINE" == *"sent=600"* ]]'
    for pulledFile in pull.flv pull.mkv; do
        PROBE=$("$FF/ffprobe" -v error -count_frames -show_entries stream=codec_name,width,height,nb_read_frames -of csv=p=0 "$OUT/$pulledFile" 2>/dev/null | grep . | head -1)
        ERROR_LINES=$("$FF/ffmpeg" -v error -i "$OUT/$pulledFile" -f null - 2>&1 | wc -l | tr -d ' ')
        check "${pulledFile}：${PROBE}，解码报错 ${ERROR_LINES} 行" '[[ "$PROBE" == h264,1920,1080,* ]] && [ "$ERROR_LINES" = 0 ]'
    done
else
    echo "  跳过推流：SRS 没在跑"
fi
echo "输出在 $OUT"
[ $FAILED -eq 0 ] && echo "=== 全部通过" || echo "=== 有失败"
exit $FAILED
