#!/bin/sh
# 编译 → adb push 程序和脚本 → adb shell 运行，全走 USB。
# 用法：./run_on_board_with_mac.sh chain                     打印整条链路（scripts/print_camera_chain.sh）
#       ./run_on_board_with_mac.sh findnode                  按名字找 mainpath 节点
#       ./run_on_board_with_mac.sh chipid
#       ./run_on_board_with_mac.sh sensorregs [/dev/v4l-subdevN] [次数]
#       ./run_on_board_with_mac.sh capture <video 节点|auto> <帧数> <输出.h264> [宽 高]   auto = 按名字查
#       ./run_on_board_with_mac.sh compare3a                 3A 对照实验：开 / 关 / 手动曝光两档 / 再开，各采 60 帧，拉回 Mac 各抽一张 JPG
BIN_NAME=n13_camera_pipeline
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
REMOTE_SCRIPT_DIR=$REMOTE_DIR/n13_scripts

cd "$(dirname "$0")" || exit 1
ADB=${ADB:-adb}
command -v "$ADB" >/dev/null 2>&1 || { echo "找不到 adb" >&2; exit 1; }
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"

CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" || exit 1

$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子，先 adb devices 看看" >&2; exit 1; }
$ADB shell "mkdir -p $REMOTE_SCRIPT_DIR /userdata/av" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null || exit 1
$ADB push scripts/. "$REMOTE_SCRIPT_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
BIN="$REMOTE_DIR/$BIN_NAME"
FIND_NODE="sh $REMOTE_SCRIPT_DIR/find_video_node.sh"

case "$1" in
    chain) exec $ADB shell "sh $REMOTE_SCRIPT_DIR/print_camera_chain.sh" < /dev/null ;;
    findnode) exec $ADB shell "$FIND_NODE" < /dev/null ;;
    capture)
        shift
        if [ "$1" = "auto" ]; then shift; set -- "\$($FIND_NODE 2>/dev/null | tail -1)" "$@"; fi
        exec $ADB shell "$BIN capture $*" < /dev/null ;;
    compare3a)
        # 控件范围（2026-11-29 v4l2-ctl --list-ctrls 实测）：exposure 4～2242 行，analogue_gain 0～240。
        # 第 1 段 3A 开着；第 2 段 停 3A（停之前留下的曝光/增益不会再变）；第 3、4 段 3A 停着手动改曝光/增益；第 5 段 重新起 3A
        OUT_DIR=${OUT_DIR:-/tmp/n13_3a}
        mkdir -p "$OUT_DIR"
        $ADB shell "
            NODE=\$($FIND_NODE 2>/dev/null | tail -1)
            SUBDEV=\$(media-ctl -d \$(for m in /dev/media*; do media-ctl -d \$m -p 2>/dev/null | grep -q imx415 && echo \$m && break; done) -e 'm00_b_imx415 3-001a')
            echo \"mainpath \$NODE，sensor 子设备 \$SUBDEV\"
            $BIN capture \$NODE 60 /userdata/av/n13_3a_1_on.h264 && $BIN sensorregs \$SUBDEV 1
            /etc/init.d/S40rkaiq_3A stop; sleep 1; echo \"rkaiq pid：\$(pidof rkaiq_3A_server || echo 已停)\"
            $BIN capture \$NODE 60 /userdata/av/n13_3a_2_off.h264 && $BIN sensorregs \$SUBDEV 1
            v4l2-ctl -d \$SUBDEV -c exposure=100,analogue_gain=0 && $BIN capture \$NODE 60 /userdata/av/n13_3a_3_dark.h264 && $BIN sensorregs \$SUBDEV 1
            v4l2-ctl -d \$SUBDEV -c exposure=2242,analogue_gain=240 && $BIN capture \$NODE 60 /userdata/av/n13_3a_4_bright.h264 && $BIN sensorregs \$SUBDEV 1
            /etc/init.d/S40rkaiq_3A start; sleep 3; echo \"rkaiq pid：\$(pidof rkaiq_3A_server || echo 没起来)\"
            $BIN capture \$NODE 60 /userdata/av/n13_3a_5_on_again.h264 && $BIN sensorregs \$SUBDEV 1
        " < /dev/null
        for name in 1_on 2_off 3_dark 4_bright 5_on_again; do
            $ADB pull "/userdata/av/n13_3a_$name.h264" "$OUT_DIR/" >/dev/null &&
                /usr/local/ffmpeg/4.4/bin/ffmpeg -v error -y -i "$OUT_DIR/n13_3a_$name.h264" -vf "select=eq(n\,59),scale=640:-2" -frames:v 1 "$OUT_DIR/n13_3a_$name.jpg" &&
                echo "$OUT_DIR/n13_3a_$name.jpg（平均亮度 $(/usr/local/ffmpeg/4.4/bin/ffmpeg -v error -i "$OUT_DIR/n13_3a_$name.jpg" -vf signalstats,metadata=print:key=lavfi.signalstats.YAVG -f null - 2>&1 | sed -n 's/.*YAVG=//p' | head -1)）"
        done
        exit 0 ;;
    *) exec $ADB shell "$BIN $*" < /dev/null ;;
esac
