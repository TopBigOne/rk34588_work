#!/bin/sh
# 在板子上跑：按实体名找 imx415 对应的 ISP mainpath 节点，不写死 /dev/video22。
# 两张 media 图要串起来：sensor 在 CIF 的图里（model 形如 rkcif-mipi-lvds2）；
# ISP 的图里有一个同名实体（rkcif-mipi-lvds2，就是 CIF 的 sditf 输出，作为 ISP 的输入），同一张图里的 rkisp_mainpath 就是要找的。
# 用法：sh find_video_node.sh [sensor 名字，默认 imx415]   输出：最后一行是 /dev/videoN；找不到返回 1
SENSOR_NAME=${1:-imx415}
CIF_MEDIA=""
for media in /dev/media*; do
    if media-ctl -d "$media" -p 2>/dev/null | grep -q "entity.*$SENSOR_NAME"; then
        CIF_MEDIA=$media
        break
    fi
done
[ -n "$CIF_MEDIA" ] || { echo "没有哪张 media 图里有 $SENSOR_NAME：dmesg | grep -i $SENSOR_NAME 看驱动探测到没有" >&2; exit 1; }
CIF_MODEL=$(media-ctl -d "$CIF_MEDIA" -p | awk '$1 == "model" {print $2}')
SENSOR_ENTITY=$(media-ctl -d "$CIF_MEDIA" -p | grep "entity.*$SENSOR_NAME" | sed 's/^- entity [0-9]*: \(.*\) ([0-9]* pad.*/\1/')
SENSOR_SUBDEV=$(media-ctl -d "$CIF_MEDIA" -e "$SENSOR_ENTITY")
echo "sensor：$SENSOR_ENTITY → $SENSOR_SUBDEV（$CIF_MEDIA，model $CIF_MODEL）" >&2
for media in /dev/media*; do
    [ "$media" = "$CIF_MEDIA" ] && continue
    if media-ctl -d "$media" -p 2>/dev/null | grep -q "entity [0-9]*: $CIF_MODEL ("; then
        VIDEO_NODE=$(media-ctl -d "$media" -e rkisp_mainpath 2>/dev/null)
        echo "ISP：$media（driver $(media-ctl -d "$media" -p | awk '$1 == "driver" && NF == 2 {print $2}')）的输入是 $CIF_MODEL" >&2
        echo "$VIDEO_NODE"
        exit 0
    fi
done
echo "找到了 $CIF_MEDIA，但没有哪张 ISP 图的输入是 $CIF_MODEL" >&2
exit 1
