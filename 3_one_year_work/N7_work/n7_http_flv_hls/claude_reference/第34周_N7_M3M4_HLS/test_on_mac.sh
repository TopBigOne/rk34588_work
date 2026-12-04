#!/bin/bash
# Mac 上的端到端测试：编译 → 单元测试 → M1 写 FLV 用 ffprobe 查 → M2 起服务，用 curl 拉流再 ffprobe 查
# → M3 同时出 HTTP-FLV 和 HLS，查 m3u8、分片、整条 HLS 能不能解码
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

echo "=== M3：HTTP-FLV + HLS（2 秒分片，跑 20 秒）"
HLS_DIR="$OUT/hls"
"$BIN" m3 "$INPUT" web 20 2000 "$HLS_DIR" > "$OUT/m3.log" 2>&1 &
SERVER_PID=$!
sleep 13
curl -s --max-time 3 http://localhost:8080/hls/live.m3u8 > "$OUT/live1.m3u8"
sleep 2.2
curl -s --max-time 3 http://localhost:8080/hls/live.m3u8 > "$OUT/live2.m3u8"
sed 's/^/    /' "$OUT/live2.m3u8"
SEQUENCE1=$(sed -n 's/#EXT-X-MEDIA-SEQUENCE://p' "$OUT/live1.m3u8")
SEQUENCE2=$(sed -n 's/#EXT-X-MEDIA-SEQUENCE://p' "$OUT/live2.m3u8")
check "m3u8 有 EXTM3U、TARGETDURATION:2、没有 ENDLIST" 'grep -q "^#EXTM3U" "$OUT/live2.m3u8" && grep -q "TARGETDURATION:2$" "$OUT/live2.m3u8" && ! grep -q ENDLIST "$OUT/live2.m3u8"'
check "列表里 5 个分片，每个 EXTINF 2.000" '[ "$(grep -c "^#EXTINF:2.000," "$OUT/live2.m3u8")" = 5 ]'
check "2.2 秒后 MEDIA-SEQUENCE +1（${SEQUENCE1} → ${SEQUENCE2}）" '[ $((SEQUENCE2 - SEQUENCE1)) -eq 1 ]'
check "每个分片前都有 PROGRAM-DATE-TIME" '[ "$(grep -c "^#EXT-X-PROGRAM-DATE-TIME:20" "$OUT/live2.m3u8")" = 5 ]'
SEGMENT=$(grep '^seg' "$OUT/live2.m3u8" | tail -1)
curl -s -D "$OUT/seg.headers" --max-time 3 "http://localhost:8080/hls/$SEGMENT" -o "$OUT/seg.ts"
check "分片 Content-Type: video/mp2t" 'grep -qi "content-type: video/mp2t" "$OUT/seg.headers"'
check "分片大小是 188 的倍数（$(stat -f %z "$OUT/seg.ts") 字节）" '[ $(( $(stat -f %z "$OUT/seg.ts") % 188 )) -eq 0 ]'
SEG_INFO=$("$FF/ffprobe" -v error -count_frames -show_entries stream=codec_name,width,height,nb_read_frames -of csv=p=0 "$OUT/seg.ts" | grep . | head -1)  # TS 的流会在 program 段落里再打印一遍
check "分片 ffprobe = h264,1920,1080,60（实际 ${SEG_INFO}）" '[ "$SEG_INFO" = "h264,1920,1080,60" ]'
SEG_DURATION=$("$FF/ffprobe" -v error -show_entries format=duration -of csv=p=0 "$OUT/seg.ts")
check "分片 duration ≈ 2.0（实际 ${SEG_DURATION}）" '[[ "$SEG_DURATION" =~ ^(1\.9[6-9]|2\.0[0-4]) ]]'
SEG_FIRST=$("$FF/ffprobe" -v error -show_entries packet=flags -of csv=p=0 "$OUT/seg.ts" | head -1)
check "分片第一帧是关键帧（${SEG_FIRST}）" '[[ "$SEG_FIRST" == K* ]]'
check "分片单独解码无报错" '[ -z "$("$FF/ffmpeg" -v error -i "$OUT/seg.ts" -f null - 2>&1)" ]'
HLS_ERRORS=$(with_timeout 30 "$FF/ffmpeg" -v error -i http://localhost:8080/hls/live.m3u8 -t 4 -f null - 2>&1 | head -3)
check "ffmpeg 通过 HTTP 拉 m3u8 解码 4 秒无报错${HLS_ERRORS:+（$HLS_ERRORS）}" '[ -z "$HLS_ERRORS" ]'
curl -s --max-time 3 http://localhost:8080/live.flv -o "$OUT/m3_live.flv"
M3_FLV=$("$FF/ffprobe" -v error -select_streams v -show_entries stream=codec_name -of csv=p=0 "$OUT/m3_live.flv")
check "M3 里 HTTP-FLV 同时可用（${M3_FLV}）" '[ "$M3_FLV" = h264 ]'
wait $SERVER_PID
SERVER_EXIT_CODE=$?
check "服务正常退出（退出码 ${SERVER_EXIT_CODE}）" '[ $SERVER_EXIT_CODE -eq 0 ]'
SEGMENT_FILE_COUNT=$(ls "$HLS_DIR" | grep -c '^seg')
check "旧分片会删：目录里分片数 ≤ 5 + 2 + 1（实际 ${SEGMENT_FILE_COUNT}）" '[ $SEGMENT_FILE_COUNT -le 8 ]'
grep -E "已出|HLS" "$OUT/m3.log" | tail -2 | sed 's/^/  /'

echo "输出在 $OUT"
[ $FAILED -eq 0 ] && echo "=== 全部通过" || echo "=== 有失败"
exit $FAILED
