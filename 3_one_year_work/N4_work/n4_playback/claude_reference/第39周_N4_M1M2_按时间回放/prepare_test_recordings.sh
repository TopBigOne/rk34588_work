#!/bin/sh
# 在板子上造 N4 的测试录像（全程 USB / adb）：
#   1. 推 N3 第 14 周的 n3_recorder（板子版）和 aaa.264 到板子
#   2. n3_recorder m4 尽快录 4 段 × 60 秒 fMP4 + 索引到 /userdata/n4_test_rec
#   3. 把索引拉回 Mac，删掉第 3 段的记录，推回去；板子上删掉第 3 段文件 → 段 1 和段 2 之间空 60 秒
# 用法：./prepare_test_recordings.sh
cd "$(dirname "$0")" || exit 1
N3_DIR=../../../../N3_work/n3_recorder/claude_reference/第14周_N3_M4_循环覆盖和断电保护
N3_BIN="$N3_DIR/build/n3_recorder"
LOCAL_INPUT=${LOCAL_INPUT:-/Users/dev/Documents/AV/rk_test_data/aaa.264}
REMOTE_DIR=/tmp/CLion/run
REMOTE_INPUT=/userdata/av/aaa.264
RECORD_ROOT=/userdata/n4_test_rec
DB_LOCAL=build/record_index.db

ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子，先 adb devices 看看" >&2; exit 1; }

CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
"$CMAKE" --build "$N3_DIR/build" --target n3_recorder || { echo "N3 板子版编译失败（先在 N3 第 14 周目录配置 build/）" >&2; exit 1; }

# 板子的 adbd 不传回退出码（Day 8 实测），要让板子 echo 结果
$ADB shell "mkdir -p $REMOTE_DIR /userdata/av" < /dev/null
INPUT_STATE=$($ADB shell "test -f $REMOTE_INPUT && echo yes || echo no" < /dev/null | tr -d '\r')
if [ "$INPUT_STATE" != "yes" ]; then
    $ADB push "$LOCAL_INPUT" "$REMOTE_INPUT" || exit 1
fi
$ADB push "$N3_BIN" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/n3_recorder" < /dev/null

echo "=== 录 4 段（尽快，不按实时）==="
$ADB shell "rm -rf $RECORD_ROOT; mkdir -p $RECORD_ROOT; . /etc/profile; $REMOTE_DIR/n3_recorder m4 $REMOTE_INPUT $RECORD_ROOT 240 60 2000 0" < /dev/null | tail -3

echo "=== 删掉第 3 段造空档 ==="
mkdir -p build
$ADB pull "$RECORD_ROOT/record_index.db" "$DB_LOCAL" >/dev/null || exit 1
THIRD_FILE=$(sqlite3 "$DB_LOCAL" "SELECT file_path FROM recordings ORDER BY start_time_ms LIMIT 1 OFFSET 2")
[ -n "$THIRD_FILE" ] || { echo "录出来不到 3 段" >&2; exit 1; }
sqlite3 "$DB_LOCAL" "DELETE FROM recordings WHERE file_path = '$THIRD_FILE'"
$ADB push "$DB_LOCAL" "$RECORD_ROOT/record_index.db" >/dev/null || exit 1
$ADB shell "rm -f $THIRD_FILE" < /dev/null
sqlite3 -header -column "$DB_LOCAL" "SELECT id, start_time_ms, end_time_ms, size_bytes, file_path FROM recordings ORDER BY start_time_ms"
