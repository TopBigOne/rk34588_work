#!/bin/sh
# 在 Mac 上造 N4 的测试录像：用 N3 第 14 周的 n3_recorder（Mac 版）把 aaa.264 录成 4 段 fMP4 + 索引，
# 再删掉第 3 段（文件 + 记录）造出一个 60 秒的空档 → 剩 3 段：段 0、段 1 连续，段 1 和段 2 之间空 60 秒。
# 用法：./prepare_test_recordings_on_mac.sh [输出目录]（默认 build-mac/test_recordings）
cd "$(dirname "$0")" || exit 1
N3_DIR=../../../../N3_work/n3_recorder/claude_reference/第14周_N3_M4_循环覆盖和断电保护
N3_BIN="$N3_DIR/build-mac/n3_recorder"
INPUT=${INPUT:-/Users/dev/Documents/AV/rk_test_data/aaa.264}
OUTPUT_DIR=${1:-build-mac/test_recordings}

[ -x "$N3_BIN" ] || { echo "没有 $N3_BIN：先在 N3 第 14 周目录 cmake -B build-mac 编一下" >&2; exit 1; }
rm -rf "$OUTPUT_DIR" && mkdir -p "$OUTPUT_DIR" || exit 1
OUTPUT_DIR=$(cd "$OUTPUT_DIR" && pwd) # 换成绝对路径：索引里存的文件路径从哪个目录都能打开

# m4 参数：输入 根目录 总秒 每段秒 配额MB 实时速度(0 = 尽快)。fMP4，正常关闭（末尾有 mfra）
"$N3_BIN" m4 "$INPUT" "$OUTPUT_DIR" 240 60 2000 0 || exit 1

DB="$OUTPUT_DIR/record_index.db"
THIRD_FILE=$(sqlite3 "$DB" "SELECT file_path FROM recordings ORDER BY start_time_ms LIMIT 1 OFFSET 2")
[ -n "$THIRD_FILE" ] || { echo "录出来不到 3 段" >&2; exit 1; }
rm -f "$THIRD_FILE"
sqlite3 "$DB" "DELETE FROM recordings WHERE file_path = '$THIRD_FILE'"
echo "=== 删掉第 3 段造空档：$THIRD_FILE"
sqlite3 -header -column "$DB" "SELECT id, start_time_ms, end_time_ms, size_bytes, file_path FROM recordings ORDER BY start_time_ms"
