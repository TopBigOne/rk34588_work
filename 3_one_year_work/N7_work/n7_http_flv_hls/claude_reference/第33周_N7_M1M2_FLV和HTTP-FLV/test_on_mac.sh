#!/bin/bash
# Mac 上的端到端测试：编译 → 单元测试 → M1 写 FLV 用 ffprobe 查 → M2 起服务，用 curl 拉流再 ffprobe 查
# 用法：./test_on_mac.sh <GOP30 的测试码流.h264>
#   测试码流从板子拉：adb pull /userdata/av/n7_gop30_1080p.h264 /tmp/（先跑过 prepare_test_stream_on_board.sh）
# 要求 Mac 的 8080 端口空着
set -u
cd "$(dirname "$0")" || exit 1
INPUT=${1:?用法：$0 <测试码流.h264>}
FF=/usr/local/ffmpeg/4.4/bin
OUT=${OUT_DIR:-$(mktemp -d)}
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
NINJA=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja
BIN=build-mac/n7_http_flv_hls
export NO_COLOR=1
FAILED=0
check() { if eval "$2"; then echo "  通过：$1"; else echo "  失败：$1"; FAILED=1; fi; }
# 带超时跑命令（macOS 没有 timeout）
with_timeout() { local seconds=$1; shift; perl -e 'alarm shift; exec @ARGV' "$seconds" "$@"; }

"$CMAKE" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" -B build-mac >/dev/null && "$CMAKE" --build build-mac || exit 1
echo "=== 单元测试"
with_timeout 30 build-mac/n7_mac_tests || FAILED=1

echo "=== M1：写 300 帧 FLV"
with_timeout 60 "$BIN" m1 "$INPUT" "$OUT/m1.flv" 300 >/dev/null
STREAM=$("$FF/ffprobe" -v error -count_frames -show_entries stream=codec_name,width,height,nb_read_frames -of csv=p=0 "$OUT/m1.flv")
check "ffprobe = h264,1920,1080,300（实际 ${STREAM}）" '[ "$STREAM" = "h264,1920,1080,300" ]'
FIRST=$("$FF/ffprobe" -v error -show_entries packet=pts_time,flags -of csv=p=0 "$OUT/m1.flv" | head -2 | tr '\n' ' ')
check "前两个包 pts 0 / 0.033，第一个是关键帧（实际 ${FIRST}）" '[ "$FIRST" = "0.000000,K_ 0.033000,__ " ]'
check "ffmpeg 解码无报错" '[ -z "$("$FF/ffmpeg" -v error -i "$OUT/m1.flv" -f null - 2>&1)" ]'

echo "=== M2：HTTP-FLV（跑 20 秒）"
if lsof -nP -iTCP:8080 -sTCP:LISTEN >/dev/null 2>&1; then echo "8080 被占用（上次没退出的 n7_http_flv_hls？）"; exit 1; fi
"$BIN" m2 "$INPUT" web 20 > "$OUT/m2.log" 2>&1 &
SERVER_PID=$!
sleep 1
curl -s --max-time 3 http://localhost:8080/api/time > "$OUT/time.json"
check "/api/time 返回 JSON（$(cat "$OUT/time.json")）" 'grep -q boardTimeMs "$OUT/time.json"'
check "/flv_player.html 200" '[ "$(curl -s -o /dev/null -w %{http_code} http://localhost:8080/flv_player.html)" = 200 ]'
check "/ 返回 index.html" 'curl -s http://localhost:8080/ | grep -q "N7 直播"'
check "/../etc/passwd 404" '[ "$(curl -s --path-as-is -o /dev/null -w %{http_code} http://localhost:8080/../etc/passwd)" = 404 ]'
# 同时开 3 个客户端各拉 5 秒
for clientIndex in 1 2 3; do
    curl -s -D "$OUT/live$clientIndex.headers" --max-time 5 http://localhost:8080/live.flv -o "$OUT/live$clientIndex.flv" &
done
wait %2 %3 %4 2>/dev/null
sleep 1
check "响应头有 Transfer-Encoding: chunked" 'grep -qi "transfer-encoding: chunked" "$OUT/live1.headers"'
check "以 46 4c 56 01 01 00 00 00 09 开头" '[ "$(xxd -p -l 9 "$OUT/live1.flv")" = "464c56010100000009" ]'
for clientIndex in 1 2 3; do
    FRAMES=$("$FF/ffprobe" -v error -select_streams v -count_frames -show_entries stream=codec_name,nb_read_frames -of csv=p=0 "$OUT/live$clientIndex.flv" 2>/dev/null)
    check "客户端 ${clientIndex}：h264，5 秒 120～150 帧（先等最多 1 秒关键帧）（实际 ${FRAMES}）" '[[ "$FRAMES" =~ ^h264,1[2-5][0-9]$ ]]'
done
FIRST_LIVE=$("$FF/ffprobe" -v error -select_streams v -show_entries packet=pts_time,flags -of csv=p=0 "$OUT/live1.flv" | head -1)
check "直播第一帧是关键帧、时间戳 0（实际 ${FIRST_LIVE}）" '[ "$FIRST_LIVE" = "0.000000,K_" ]'
wait $SERVER_PID
SERVER_EXIT_CODE=$?
check "服务正常退出（退出码 ${SERVER_EXIT_CODE}）" '[ $SERVER_EXIT_CODE -eq 0 ]'
grep -E "会话结束|客户端|已出" "$OUT/m2.log" | sed 's/^/  /'

echo "输出在 $OUT"
[ $FAILED -eq 0 ] && echo "=== 全部通过" || echo "=== 有失败"
exit $FAILED
