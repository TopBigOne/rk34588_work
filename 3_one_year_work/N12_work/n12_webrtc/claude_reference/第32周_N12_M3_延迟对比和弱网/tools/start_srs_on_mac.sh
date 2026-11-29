#!/bin/bash
# Mac 上起 SRS 7（RTMP 1935 进，RTMP 1935 / RTSP 8554 出）。Ctrl+C 停
# SRS 源码：/Users/dev/Documents/AV/srs；可执行文件优先用 CLion 编好的 cmake/cmake-build-debug/srs，其次 objs/srs
set -e
SRS_TRUNK=/Users/dev/Documents/AV/srs/trunk
CONF="$(cd "$(dirname "$0")" && pwd)/srs_n12.conf"
for candidate in "$SRS_TRUNK/objs/srs" "$SRS_TRUNK/cmake/cmake-build-debug/srs"; do
    if [ -x "$candidate" ]; then SRS_BIN=$candidate; break; fi
done
if [ -z "$SRS_BIN" ]; then
    echo "没找到编好的 SRS：cd $SRS_TRUNK && ./configure && make（没验证过，见 SRS 文档）" >&2
    exit 1
fi
cd "$SRS_TRUNK"   # SRS 按相对路径找 objs/ 等目录
exec "$SRS_BIN" -c "$CONF"
