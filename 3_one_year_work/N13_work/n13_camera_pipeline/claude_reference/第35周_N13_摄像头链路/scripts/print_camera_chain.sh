#!/bin/sh
# 在板子上跑：把 sensor → MIPI D-PHY → CSI-2 → CIF → ISP → mainpath 每一站的格式打成一张表，和设备树对照。
# 用法：sh print_camera_chain.sh（和 find_video_node.sh 放在同一个目录）
SCRIPT_DIR=$(dirname "$0")
echo "=== 驱动探测日志（设备树 4 个口都声明了 imx415；没插摄像头的口读 chip ID 失败，报 Unexpected sensor id）"
dmesg | grep -iE "imx415 [0-9]+-001a: (Detected|Unexpected)"
echo "=== media 设备"
for media in /dev/media*; do
        echo "$media：driver $(media-ctl -d "$media" -p 2>/dev/null | awk '$1 == "driver" && NF == 2 {print $2}')，model $(media-ctl -d "$media" -p 2>/dev/null | awk '$1 == "model" {print $2}')"
done
VIDEO_NODE=$(sh "$SCRIPT_DIR/find_video_node.sh" 2>/dev/null | tail -1)
CIF_MEDIA=""
for media in /dev/media*; do
    media-ctl -d "$media" -p 2>/dev/null | grep -q "entity.*imx415" && { CIF_MEDIA=$media; break; }
done
ISP_MEDIA=""
for media in /dev/media*; do
    [ "$(media-ctl -d "$media" -e rkisp_mainpath 2>/dev/null)" = "$VIDEO_NODE" ] && { ISP_MEDIA=$media; break; }
done
SENSOR_ENTITY=$(media-ctl -d "$CIF_MEDIA" -p | grep "entity.*imx415" | sed 's/^- entity [0-9]*: \(.*\) ([0-9]* pad.*/\1/')
# --get-v4l2 '"实体名":pad号' 打印这个 pad 上协商好的格式（media bus 格式 / 宽×高）
print_pad() { printf "%-34s %-22s %s\n" "$1" "$2" "$(media-ctl -d "$3" --get-v4l2 "\"$4\":$5" 2>/dev/null | head -1 | tr -s ' \t' ' ')"; }
echo "=== 每一站（站名 | 节点 | 格式）"
print_pad "① sensor $SENSOR_ENTITY" "$(media-ctl -d "$CIF_MEDIA" -e "$SENSOR_ENTITY")" "$CIF_MEDIA" "$SENSOR_ENTITY" 0
print_pad "② MIPI D-PHY rockchip-csi2-dphy0" "$(media-ctl -d "$CIF_MEDIA" -e rockchip-csi2-dphy0)" "$CIF_MEDIA" rockchip-csi2-dphy0 0
print_pad "③ CSI-2 rockchip-mipi-csi2" "$(media-ctl -d "$CIF_MEDIA" -e rockchip-mipi-csi2)" "$CIF_MEDIA" rockchip-mipi-csi2 0
print_pad "④ ISP 输入 rkisp-isp-subdev:0" "$(media-ctl -d "$ISP_MEDIA" -e rkisp-isp-subdev)" "$ISP_MEDIA" rkisp-isp-subdev 0
print_pad "⑤ ISP 输出 rkisp-isp-subdev:2" "$(media-ctl -d "$ISP_MEDIA" -e rkisp-isp-subdev)" "$ISP_MEDIA" rkisp-isp-subdev 2
printf "%-34s %-22s %s\n" "⑥ mainpath（我们采集的）" "$VIDEO_NODE" "$(v4l2-ctl -d "$VIDEO_NODE" --get-fmt-video 2>/dev/null | grep -E 'Width|Pixel Format' | tr -s ' \t' ' ' | tr '\n' ' ')"
echo "=== 3A"
echo "rkaiq_3A_server pid：$(pidof rkaiq_3A_server || echo 没在跑)；IQ 文件：$(ls /etc/iqfiles/ 2>/dev/null | grep -i imx415)"
