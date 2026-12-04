#!/bin/bash
# Mac 上的端到端自测（不需要真 IPC）：
# SRS + ffmpeg 把 aaa.264 推成 rtsp://127.0.0.1:8554/live/n8main → 起假 IPC（tools/fake_onvif_device）→
# M1 组播发现 → M2 拿 RTSP 地址并用 libavformat 拉流 → 故障注入（密码错、Created 偏 1 小时、设备时钟快 1 小时、设备不在线）。
# 用法：./test_on_mac.sh [H.264 文件，默认 aaa.264]
# 需要先起 SRS：3_one_year_work/N12_work/n12_webrtc/claude_reference/第32周_N12_M3_延迟对比和弱网/tools/start_srs_on_mac.sh
set -u
cd "$(dirname "$0")" || exit 1
INPUT=${1:-/Users/dev/Documents/AV/rk_test_data/aaa.264}
FF=/usr/local/ffmpeg/4.4/bin
OUT=${OUT_DIR:-$(mktemp -d)}
mkdir -p "$OUT"
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
NINJA=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja
BIN=build-mac/n8_onvif
FAKE=build-mac/fake_onvif_device
export NO_COLOR=1
FAILED=0
check() { if eval "$2"; then echo "  通过：$1"; else echo "  失败：$1"; FAILED=1; fi; }
with_timeout() { local seconds=$1; shift; perl -e 'alarm shift; exec @ARGV' "$seconds" "$@"; }
start_fake() { "$FAKE" --run-seconds 60 "$@" > "$OUT/fake.log" 2>&1 & FAKE_PID=$!; sleep 0.5; }
stop_fake() { kill -INT "$FAKE_PID" 2>/dev/null; wait "$FAKE_PID" 2>/dev/null; }

"$CMAKE" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" -B build-mac >/dev/null && "$CMAKE" --build build-mac >/dev/null || exit 1
echo "=== 单元测试"
with_timeout 30 build-mac/n8_mac_tests | tail -1 || FAILED=1
if lsof -nP -iUDP:3702 >/dev/null 2>&1 || lsof -nP -iTCP:8899 -sTCP:LISTEN >/dev/null 2>&1; then echo "3702 / 8899 被占用"; exit 1; fi

HAS_SRS=0
if lsof -nP -iTCP:1935 -sTCP:LISTEN >/dev/null 2>&1 && lsof -nP -iTCP:8554 -sTCP:LISTEN >/dev/null 2>&1; then
    HAS_SRS=1
    "$FF/ffmpeg" -v error -re -stream_loop -1 -i "$INPUT" -c copy -f flv rtmp://127.0.0.1:1935/live/n8main >/dev/null 2>&1 &
    FEEDER_PID=$!
    sleep 2
else
    echo "  SRS 没在跑：M2 只拿地址，不拉流"
fi
STREAM_ARGS=$([ $HAS_SRS = 1 ] && echo "" || echo "--no-stream")

echo "=== M1：组播发现"
start_fake
with_timeout 15 "$BIN" m1 --wait-ms 1500 > "$OUT/m1.log" 2>&1
check "发现 1 台设备" 'grep -q "发现 1 台设备" "$OUT/m1.log"'
check "XAddrs = http://127.0.0.1:8899/onvif/device_service" 'grep -q "XAddrs http://127.0.0.1:8899/onvif/device_service" "$OUT/m1.log"'
check "Scopes 里有设备名" 'grep -q "name/N8FakeIPC" "$OUT/m1.log"'

echo "=== M2：拿 RTSP 地址 + 拉流"
with_timeout 30 "$BIN" m2 --wait-ms 1500 $STREAM_ARGS > "$OUT/m2.log" 2>&1
M2_EXIT=$?
check "退出码 0" '[ $M2_EXIT -eq 0 ]'
check "2 个码流：Profile_1 1920x1080、Profile_2 640x360" 'grep -q "Profile_1 H264 1920x1080 rtsp://127.0.0.1:8554/live/n8main" "$OUT/m2.log" && grep -q "Profile_2 H264 640x360" "$OUT/m2.log"'
check "通道配置带账号" 'grep -q "rtsp://admin:n8pass@127.0.0.1:8554/live/n8main" /tmp/n8_discovered_channels.conf'
[ $HAS_SRS = 1 ] && check "拉流成功：$(grep -o '拉流成功.*' "$OUT/m2.log")" 'grep -q "拉流成功：h264 1920x1080" "$OUT/m2.log"'
check "假 IPC 没有鉴权失败" 'grep -q "鉴权失败 0 次" <(stop_fake; cat "$OUT/fake.log")'

echo "=== 故障注入 ① 密码错"
start_fake
with_timeout 30 "$BIN" m2 --wait-ms 1500 --password wrong --no-stream > "$OUT/f1.log" 2>&1
F1_EXIT=$?
stop_fake
check "退出码 1，打印鉴权失败（NotAuthorized）" '[ $F1_EXIT -eq 1 ] && grep -q "ter:NotAuthorized → 鉴权失败" "$OUT/f1.log"'
check "假 IPC 记的原因是 PasswordDigest 不对" 'grep -q "用户名或 PasswordDigest 不对" "$OUT/fake.log"'

echo "=== 故障注入 ② Created 故意偏 3600 秒（设备只允许 300 秒）"
start_fake
with_timeout 30 "$BIN" m2 --wait-ms 1500 --clock-skew 3600 --no-stream > "$OUT/f2.log" 2>&1
F2_EXIT=$?
stop_fake
check "退出码 1，鉴权失败" '[ $F2_EXIT -eq 1 ] && grep -q "鉴权失败" "$OUT/f2.log"'
check "假 IPC 记的原因是时钟差" 'grep -q "Created 和设备时钟差 3600 秒" "$OUT/fake.log"'

echo "=== 设备时钟快 1 小时：客户端用 GetSystemDateAndTime 校正后应该照样成功"
start_fake --clock-offset-seconds 3600
with_timeout 30 "$BIN" m2 --wait-ms 1500 --no-stream > "$OUT/f3.log" 2>&1
F3_EXIT=$?
stop_fake
check "退出码 0，算出时钟差 3600 秒（或 3599）" '[ $F3_EXIT -eq 0 ] && grep -qE "和本机差 (3600|3599) 秒" "$OUT/f3.log"'

echo "=== 故障注入 ③ 设备不在线"
with_timeout 15 "$BIN" m1 --wait-ms 1000 > "$OUT/f4.log" 2>&1
F4_EXIT=$?
check "发现 0 台，退出码 0（不算错）" '[ $F4_EXIT -eq 0 ] && grep -q "发现 0 台设备" "$OUT/f4.log"'
with_timeout 30 "$BIN" m2 --wait-ms 1000 --no-stream > "$OUT/f5.log" 2>&1
check "M2 拿不到地址，退出码 1" '[ $? -eq 1 ] && grep -q "一个 RTSP 地址都没拿到" "$OUT/f5.log"'

[ $HAS_SRS = 1 ] && kill "$FEEDER_PID" 2>/dev/null
echo "输出在 $OUT"
[ $FAILED -eq 0 ] && echo "=== 全部通过" || echo "=== 有失败"
exit $FAILED
