#!/bin/sh
# 在 Mac 上执行：编译 → 推到板子 → 按一张参数表在板子上逐个编码 →（默认）在板子上算 PSNR / SSIM
# 用法：scripts/board_run_matrix.sh m0|m1|m2|m3|m4qp|m4sg|m5|fault
#   m0：录两段素材（静态、运动），中间会让你摆好镜头再按回车
#   m1：4 种码控 × 2 段素材，4 Mbps，GOP 60，FIXQP 用 QP 28
#   m2：CBR 1/2/4/6/8 Mbps × 2 段素材
#   m3：CBR 4 Mbps，GOP 30/60/120 × 2 段素材，素材循环 3 遍（900 帧 = 30 秒）；之后在 Mac 上跑 mac_seek_test.sh m3
#   m4qp：FIXQP QP 20/24/28/32/36/40 × 2 段素材
#   m4sg：普通 GOP 60 vs smart GOP（GOP 300、vi_len 30），VBR 为主、CBR 对照，4 Mbps，素材循环 3 遍
#         SMART_GOP_LEN、SMART_VI_LEN 可以改（计划：先 probe 两三组再定）
#   m5：MPP CBR vs x264（ultrafast / veryfast / medium）CBR，2 / 4 Mbps × 2 段素材，GOP 60；外加“只读不编”的 CPU 基线
#   fault：3 次故意设错参数的编码（名字是 fault_1～3，不说错在哪），只看 CSV 和 ffprobe 找原因
# 环境变量：
#   ADB_SERIAL=xxx        连了多台 adb 设备时指定板子
#   QUALITY_ON=board      board（默认）= 板子上用板子的 ffmpeg 算；mac = 不在板子上算，pull 后在 Mac 上算；none = 不算
#   BUILD_DIR=build       交叉编译目录
# 结果在板子 /userdata/n6/results/<组名>/：每次编码一个 .h264 + 一个每帧 .csv，summary.csv、quality.csv 各一份
set -u

GROUP=${1:-}
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
PROJECT_DIR=$(dirname "$SCRIPT_DIR")
BIN_NAME=n6_rate_control
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_BIN_DIR=/tmp/CLion/run
BOARD_DIR=/userdata/n6
BOARD_MPP_LIB=/userdata/mpp_build/lib
RESULT_DIR=$BOARD_DIR/results/$GROUP
QUALITY_ON=${QUALITY_ON:-board}
FAILED_COUNT=0

ADB=${ADB:-adb}
if [ -n "${ADB_SERIAL:-}" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

# 所有 adb shell 都加 < /dev/null：不让 adb 吃掉终端输入（N0 run 脚本里的教训）
board() {
    $ADB shell "$*" < /dev/null
}

build_and_push() {
    CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
    "$CMAKE" --build "$PROJECT_DIR/$BUILD_DIR" --target "$BIN_NAME" || exit 1
    if ! $ADB get-state >/dev/null 2>&1; then
        echo "adb 没找到板子：执行 adb devices 看看" >&2
        exit 1
    fi
    board "mkdir -p $REMOTE_BIN_DIR $BOARD_DIR" || exit 1
    $ADB push "$PROJECT_DIR/$BUILD_DIR/$BIN_NAME" "$REMOTE_BIN_DIR/" >/dev/null || exit 1
    board "chmod +x $REMOTE_BIN_DIR/$BIN_NAME" || exit 1
}

run_on_board_bin() {
    board "LD_LIBRARY_PATH=$BOARD_MPP_LIB NO_COLOR=1 $REMOTE_BIN_DIR/$BIN_NAME $*"
}

# 用法：run_encode 名字 素材（static / motion） 其余参数...         → MPP
#       run_subcommand x264 名字 素材 其余参数...                     → x264
run_encode() {
    run_subcommand encode "$@"
}

run_subcommand() {
    subcommandName=$1
    runName=$2
    materialName=$3
    shift 3
    echo "=== $runName"
    if ! run_on_board_bin "$subcommandName" --input "$BOARD_DIR/${materialName}_1080p.nv12" \
        --output "$RESULT_DIR/$runName.h264" --stats "$RESULT_DIR/$runName.csv" \
        --summary "$RESULT_DIR/summary.csv" --name "$runName" "$@"; then
        echo "失败：$runName" >&2
        FAILED_COUNT=$((FAILED_COUNT + 1))
    fi
}

prepare_result_dir() {
    board "rm -rf $RESULT_DIR && mkdir -p $RESULT_DIR" || exit 1
}

check_materials() {
    for materialName in static motion; do
        if ! board "test -f $BOARD_DIR/${materialName}_1080p.nv12"; then
            echo "板子上没有 $BOARD_DIR/${materialName}_1080p.nv12，先跑 $0 m0" >&2
            exit 1
        fi
    done
}

compute_quality_on_board() {
    if [ "$QUALITY_ON" != board ]; then
        echo "QUALITY_ON=${QUALITY_ON}：板子上不算 PSNR / SSIM"
        return
    fi
    if ! board "command -v ffmpeg >/dev/null"; then
        echo "板子上没有 ffmpeg：改用 QUALITY_ON=mac" >&2
        return
    fi
    $ADB push "$SCRIPT_DIR/quality_of_results.sh" "$BOARD_DIR/" >/dev/null || return
    board "sh $BOARD_DIR/quality_of_results.sh $RESULT_DIR $BOARD_DIR"
}

# ---------- 每组的参数表 ----------

run_group_m0() {
    board "df -h /userdata"
    printf "把镜头对着桌面，别动。按回车开始录静态素材（丢 30 帧 + 录 300 帧）："
    read -r _
    run_on_board_bin capture --output "$BOARD_DIR/static_1080p.nv12" --frames 300 || exit 1
    printf "录运动素材：在镜头前一直晃手。按回车开始："
    read -r _
    run_on_board_bin capture --output "$BOARD_DIR/motion_1080p.nv12" --frames 300 || exit 1
    board "ls -l $BOARD_DIR/*.nv12"
    echo "预期每个文件 933120000 字节（3110400 × 300）"

    # 各取第 0 帧拉回 Mac 转 PNG，看画面正不正（斜了 = stride 没处理对）
    previewDir="$PROJECT_DIR/results/m0"
    mkdir -p "$previewDir"
    for materialName in static motion; do
        board "dd if=$BOARD_DIR/${materialName}_1080p.nv12 of=$BOARD_DIR/${materialName}_f0.nv12 bs=3110400 count=1 2>/dev/null"
        $ADB pull "$BOARD_DIR/${materialName}_f0.nv12" "$previewDir/" >/dev/null
        board "rm -f $BOARD_DIR/${materialName}_f0.nv12"
        "${MAC_FFMPEG:-/usr/local/ffmpeg/4.4/bin/ffmpeg}" -hide_banner -loglevel error -y -f rawvideo -pix_fmt nv12 \
            -s 1920x1080 -i "$previewDir/${materialName}_f0.nv12" -frames:v 1 "$previewDir/${materialName}_f0.png" &&
            echo "第 0 帧：$previewDir/${materialName}_f0.png"
    done
}

run_group_m1() {
    check_materials
    prepare_result_dir
    for materialName in static motion; do
        for rcName in cbr vbr avbr fixqp; do
            run_encode "m1_${rcName}_${materialName}" "$materialName" --rc "$rcName" --bps 4000000 --gop 60 --qp 28
        done
    done
    compute_quality_on_board
}

run_group_m3() {
    check_materials
    prepare_result_dir
    for materialName in static motion; do
        for gopFrameCount in 30 60 120; do
            run_encode "m3_gop${gopFrameCount}_${materialName}" "$materialName" --rc cbr --bps 4000000 \
                --gop "$gopFrameCount" --loop 3
        done
    done
    compute_quality_on_board
}

run_group_m4qp() {
    check_materials
    prepare_result_dir
    for materialName in static motion; do
        for qp in 20 24 28 32 36 40; do
            run_encode "m4qp_qp${qp}_${materialName}" "$materialName" --rc fixqp --qp "$qp" --gop 60
        done
    done
    compute_quality_on_board
}

run_group_m4sg() {
    check_materials
    prepare_result_dir
    smartGopLength=${SMART_GOP_LEN:-300}
    smartViLength=${SMART_VI_LEN:-30}
    for materialName in static motion; do
        for rcName in vbr cbr; do
            run_encode "m4sg_${rcName}_normal_${materialName}" "$materialName" --rc "$rcName" --bps 4000000 \
                --gop 60 --loop 3
            run_encode "m4sg_${rcName}_smart_${materialName}" "$materialName" --rc "$rcName" --bps 4000000 \
                --gop "$smartGopLength" --smart-gop --vi-len "$smartViLength" --loop 3
        done
    done
    compute_quality_on_board
}

run_group_m5() {
    check_materials
    # 第 1 步 板子上的 FFmpeg 带不带 libx264、收不收 NV12（计划第 2 节的推断）
    board "ffmpeg -hide_banner -encoders 2>/dev/null | grep 264"
    board "ffmpeg -hide_banner -h encoder=libx264 2>/dev/null | grep -i 'pixel formats'"
    prepare_result_dir
    for materialName in static motion; do
        run_on_board_bin readonly --input "$BOARD_DIR/${materialName}_1080p.nv12" \
            --summary "$RESULT_DIR/summary.csv" --name "m5_readonly_${materialName}" ||
            FAILED_COUNT=$((FAILED_COUNT + 1))
        for mbps in 2 4; do
            run_encode "m5_mpp_cbr_${mbps}m_${materialName}" "$materialName" --rc cbr --bps "${mbps}000000" --gop 60
            for presetName in ultrafast veryfast medium; do
                run_subcommand x264 "m5_x264_${presetName}_${mbps}m_${materialName}" "$materialName" --rc cbr \
                    --bps "${mbps}000000" --gop 60 --preset "$presetName"
            done
        done
    done
    # 第 2 步 确认 MPP 和 x264 的码流里都只有 I / P（没有 B）
    for runName in m5_mpp_cbr_4m_motion m5_x264_medium_4m_motion; do
        echo "$runName 的帧类型统计："
        board "ffprobe -v error -show_entries frame=pict_type -of csv=p=0 $RESULT_DIR/$runName.h264 | sort | uniq -c"
    done
    compute_quality_on_board
}

run_group_fault() {
    check_materials
    prepare_result_dir
    run_encode fault_1 static --rc cbr --bps 4000000 --gop 60 --fault bps-kbps
    run_encode fault_2 motion --rc fixqp --qp 28 --gop 60 --fault fixqp-init-only
    run_encode fault_3 motion --rc avbr --bps 4000000 --gop 60 --fault rc-number-2
    compute_quality_on_board
    echo "三个都“以为”设对了（summary.csv 里的参数）。看每帧 CSV 的 sizeBytes、averageQp 和 quality.csv，说出哪里设错了"
}

run_group_m2() {
    check_materials
    prepare_result_dir
    for materialName in static motion; do
        for mbps in 1 2 4 6 8; do
            run_encode "m2_cbr_${mbps}m_${materialName}" "$materialName" --rc cbr --bps "${mbps}000000" --gop 60
        done
    done
    compute_quality_on_board
}

case "$GROUP" in
m0 | m1 | m2 | m3 | m4qp | m4sg | m5 | fault) ;;
*)
    echo "用法：$0 m0|m1|m2|m3|m4qp|m4sg|m5|fault" >&2
    exit 1
    ;;
esac

build_and_push
"run_group_$GROUP"
if [ "$GROUP" != m0 ]; then
    board "cat $RESULT_DIR/summary.csv"
    echo "下一步：scripts/pull_results.sh $GROUP && python3 scripts/mac_report.py $GROUP"
fi
if [ "$FAILED_COUNT" -gt 0 ]; then
    echo "有 $FAILED_COUNT 次编码失败" >&2
    exit 1
fi
