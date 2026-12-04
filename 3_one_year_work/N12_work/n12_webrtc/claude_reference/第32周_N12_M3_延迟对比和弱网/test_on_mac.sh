#!/bin/bash
# Mac 上的自测：编译 → 单元测试 → 发送端 n12_webrtc 和测试接收端 n12_test_receiver 在本机连（代替浏览器）。
# 用法：./test_on_mac.sh [H.264 测试文件，默认 /Users/dev/Documents/AV/rk_test_data/aaa.264]
# 要求：Mac 本机编好的 libdatachannel（doc/交叉编译libdatachannel和libwebrtc.md 第 1 节）；8000 端口空着。
# M3 的 RTMP/RTSP 要先另开终端跑 tools/start_srs_on_mac.sh，没起 SRS 时跳过这一项
set -u
cd "$(dirname "$0")" || exit 1
MILESTONES="m1 m2 m3" # 每周目录测到当周为止
INPUT=${1:-/Users/dev/Documents/AV/rk_test_data/aaa.264}
FF=/usr/local/ffmpeg/4.4/bin
OUT=${OUT_DIR:-$(mktemp -d)}
mkdir -p "$OUT"
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
NINJA=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja
SENDER=build-mac/n12_webrtc
RECEIVER=build-mac/n12_test_receiver
export NO_COLOR=1
FAILED=0
check() { if eval "$2"; then echo "  通过：$1"; else echo "  失败：$1"; FAILED=1; fi; }
with_timeout() { local seconds=$1; shift; perl -e 'alarm shift; exec @ARGV' "$seconds" "$@"; }
has_milestone() { [[ " $MILESTONES " == *" $1 "* ]]; }
result_field() { sed -n "s/.*[ ]$2=\([^ ]*\).*/\1/p" "$1" | tail -1; }
probe() { "$FF/ffprobe" -v error -count_frames -show_entries stream=codec_name,width,height,nb_read_frames -of csv=p=0 "$1" 2>/dev/null | grep . | head -1; }
decode_error_lines() { "$FF/ffmpeg" -v error -i "$1" -f null - 2>&1 | wc -l | tr -d ' '; }

"$CMAKE" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" -B build-mac >/dev/null && "$CMAKE" --build build-mac >/dev/null || exit 1
# run_on_board_with_mac.sh 做的 adb forward tcp:8000 会占住本机 127.0.0.1:8000，接收端会连到板子上去
adb forward --remove tcp:8000 >/dev/null 2>&1
if lsof -nP -iTCP:8000 -sTCP:LISTEN >/dev/null 2>&1; then echo "8000 端口被占用"; exit 1; fi

echo "=== 单元测试"
with_timeout 30 build-mac/n12_mac_tests | tail -1 || FAILED=1

echo "=== M1：WebSocket 信令 + ICE + DTLS + DataChannel"
"$SENDER" m1 ws 6 > "$OUT/m1_sender.log" 2>&1 &
sleep 1
with_timeout 20 "$RECEIVER" --url ws://127.0.0.1:8000 --seconds 4 --min-pongs 5 > "$OUT/m1_receiver.log" 2>&1
RECEIVER_EXIT=$?
wait
check "接收端退出码 0（$(grep RESULT "$OUT/m1_receiver.log")）" '[ $RECEIVER_EXIT -eq 0 ]'
check "发送端打印 connected" 'grep -q "M1: connected" "$OUT/m1_sender.log"'
check "DataChannel 收到问候" 'grep -q "hello from RK3588" "$OUT/m1_receiver.log"'

if has_milestone m2; then
    echo "=== M2：文件 → WebRTC 视频（每 3 秒发一次 PLI）"
    "$SENDER" m2 file "$INPUT" --seconds 14 > "$OUT/m2_sender.log" 2>&1 &
    sleep 2
    with_timeout 30 "$RECEIVER" --url ws://127.0.0.1:8000 --seconds 10 --output "$OUT/m2.h264" --pli-interval-ms 3000 --min-frames 200 > "$OUT/m2_receiver.log" 2>&1
    RECEIVER_EXIT=$?
    wait
    check "接收端退出码 0（帧数 $(result_field "$OUT/m2_receiver.log" frames)）" '[ $RECEIVER_EXIT -eq 0 ]'
    M2_PROBE=$(probe "$OUT/m2.h264")
    check "收到的码流 ffprobe：$M2_PROBE" '[[ "$M2_PROBE" == h264,1920,1080,* ]]'
    check "解码报错 0 行（实际 $(decode_error_lines "$OUT/m2.h264")）" '[ "$(decode_error_lines "$OUT/m2.h264")" = 0 ]'
    check "发送端收到 PLI 并请求 IDR" 'grep -q "收到 PLI → 请求 IDR" "$OUT/m2_sender.log"'
    check "第一个发出去的是关键帧" 'grep -q "第一个关键帧已发出" "$OUT/m2_sender.log"'
fi

if has_milestone m3; then
    echo "=== M3：WebRTC 发送端丢 5% + NACK 重传"
    "$SENDER" m3 file "$INPUT" --drop-percent 5 --seconds 12 > "$OUT/m3_drop_sender.log" 2>&1 &
    sleep 2
    with_timeout 30 "$RECEIVER" --url ws://127.0.0.1:8000 --seconds 8 --output "$OUT/m3_drop.h264" --min-frames 150 --min-recovered 50 > "$OUT/m3_drop_receiver.log" 2>&1
    RECEIVER_EXIT=$?
    wait
    NACKED=$(result_field "$OUT/m3_drop_receiver.log" nacked)
    RECOVERED=$(result_field "$OUT/m3_drop_receiver.log" recovered)
    check "接收端退出码 0：发现缺 ${NACKED} 个包，重传补回 ${RECOVERED} 个" '[ $RECEIVER_EXIT -eq 0 ]'
    check "全部补回（放弃 $(result_field "$OUT/m3_drop_receiver.log" given_up) 个）" '[ -n "$NACKED" ] && [ "$NACKED" = "$RECOVERED" ]'
    check "发送端收到了 NACK" 'grep -E "收到 NACK [1-9]" "$OUT/m3_drop_sender.log" | grep -q .'
    check "丢包下收到的码流解码报错 0 行（实际 $(decode_error_lines "$OUT/m3_drop.h264")）" '[ "$(decode_error_lines "$OUT/m3_drop.h264")" = 0 ]'

    if lsof -nP -iTCP:1935 -sTCP:LISTEN >/dev/null 2>&1 && lsof -nP -iTCP:8554 -sTCP:LISTEN >/dev/null 2>&1; then
        echo "=== M3：同一路同时出 WebRTC + RTMP（SRS 再转 RTSP）"
        "$SENDER" m3 file "$INPUT" --rtmp-url rtmp://127.0.0.1:1935/live/cam --seconds 16 > "$OUT/m3_sender.log" 2>&1 &
        sleep 3
        with_timeout 20 "$FF/ffmpeg" -v error -i rtmp://127.0.0.1:1935/live/cam -t 5 -c copy -y "$OUT/m3_rtmp.flv" >/dev/null 2>&1 &
        with_timeout 20 "$FF/ffmpeg" -v error -rtsp_transport tcp -i rtsp://127.0.0.1:8554/live/cam -t 5 -c copy -y "$OUT/m3_rtsp.mkv" >/dev/null 2>&1 &
        with_timeout 30 "$RECEIVER" --url ws://127.0.0.1:8000 --seconds 8 --min-frames 150 > "$OUT/m3_receiver.log" 2>&1
        RECEIVER_EXIT=$?
        wait
        check "WebRTC 接收端退出码 0（帧数 $(result_field "$OUT/m3_receiver.log" frames)）" '[ $RECEIVER_EXIT -eq 0 ]'
        for pulledFile in m3_rtmp.flv m3_rtsp.mkv; do
            PULLED_PROBE=$(probe "$OUT/$pulledFile")
            check "${pulledFile}：${PULLED_PROBE}，解码报错 $(decode_error_lines "$OUT/$pulledFile") 行" \
                '[[ "$PULLED_PROBE" == h264,1920,1080,* ]] && [ "$(decode_error_lines "$OUT/$pulledFile")" = 0 ]'
        done
        check "RTMP 只连了 1 次、没丢帧" 'grep "M3: RTMP" "$OUT/m3_sender.log" | tail -1 | grep -q "队列满丢 0 帧，连接 1 次"'
    else
        echo "  跳过 RTMP/RTSP：SRS 没在跑（tools/start_srs_on_mac.sh）"
    fi
fi

echo "输出在 $OUT"
[ $FAILED -eq 0 ] && echo "=== 全部通过" || echo "=== 有失败"
exit $FAILED
