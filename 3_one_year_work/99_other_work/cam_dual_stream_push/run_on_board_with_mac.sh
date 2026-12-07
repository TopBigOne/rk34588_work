#!/bin/sh
# 编译 → adb push → adb shell 运行，全走 USB（照 N13 的 run_on_board_with_mac.sh）。
# 用法：./run_on_board_with_mac.sh file <帧数> <板子上的输出.h264>   只编主码流写文件，跑完拉回 Mac 的 $PULL_DIR
#       ./run_on_board_with_mac.sh push                            前台推两路 RTSP，Ctrl+C 结束
#       ./run_on_board_with_mac.sh start                           后台推两路 RTSP（adb 断开也继续推），日志在板子 $REMOTE_LOG
#       ./run_on_board_with_mac.sh stop                            停后台推流（SIGINT，程序正常收尾、发 TEARDOWN）
#       ./run_on_board_with_mac.sh log                             看后台推流的日志末尾
#       ./run_on_board_with_mac.sh build                           只编译、推到板子，不运行
#       ./run_on_board_with_mac.sh debug [程序参数，默认 push]       编 Debug 版，板子上用 gdbserver 启动、停在第一条指令，
#                                                                  adb 把板子 2345 端口转到 Mac 的 localhost:2345，等 CLion 连上
BIN_NAME=cam_dual_stream_push
GDB_PORT=2345
DEBUG_SYSROOT=/Users/dev/rk-toolchain/board-sysroot
# debug 用 CLion RK3588-Debug Profile 的 build 目录：CLion 拿这里的程序读调试符号，必须和板子上跑的是同一个文件
[ "$1" = debug ] && BUILD_DIR=${BUILD_DIR:-cmake-build-rk3588-debug}
BUILD_DIR=${BUILD_DIR:-build}
REMOTE_DIR=/tmp/CLion/run
REMOTE_LOG=/tmp/cam_dual_stream_push.log
PULL_DIR=${PULL_DIR:-/tmp/cam_dual_stream_push}

cd "$(dirname "$0")" || exit 1
ADB=${ADB:-adb}
command -v "$ADB" >/dev/null 2>&1 || { echo "找不到 adb" >&2; exit 1; }
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
$ADB get-state >/dev/null 2>&1 || { echo "adb 没找到板子，先 adb devices 看看" >&2; exit 1; }

# stop / log 不用编译
case "$1" in
    stop)
        # SIGINT：程序里的信号处理只设一个退出标志，主循环看到后关推流（发 TEARDOWN）、关编码器、停摄像头
        $ADB shell "killall -INT $BIN_NAME 2>/dev/null && sleep 1; pidof $BIN_NAME > /dev/null && echo '还没退出' || echo '已停止'; tail -3 $REMOTE_LOG" < /dev/null
        exit 0 ;;
    log) exec $ADB shell "tail -20 $REMOTE_LOG" < /dev/null ;;
esac

CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake \
        "-DCMAKE_BUILD_TYPE=$([ "$1" = debug ] && echo Debug)" || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" || exit 1

$ADB shell "mkdir -p $REMOTE_DIR /userdata/av" < /dev/null || exit 1
$ADB push "$BUILD_DIR/$BIN_NAME" "$REMOTE_DIR/" >/dev/null 2>&1 || exit 1
$ADB shell "chmod +x $REMOTE_DIR/$BIN_NAME" < /dev/null || exit 1
BIN="$REMOTE_DIR/$BIN_NAME"

case "$1" in
    build) exit 0 ;;
    file)
        # $3 是板子上的输出路径，跑完拉回 Mac
        $ADB shell "$BIN $*" < /dev/null || exit 1
        mkdir -p "$PULL_DIR"
        $ADB pull "$3" "$PULL_DIR/" >/dev/null && echo "已拉回 $PULL_DIR/$(basename "$3")" ;;
    start)
        # adb shell 一退出，它启动的进程会收到 SIGHUP（默认动作是结束进程），用 "(程序 &)" 后台跑会被悄悄杀掉。
        # setsid：在新会话里运行，不再属于 adb shell 的会话；nohup：再保险，忽略 SIGHUP。
        # 最后 sleep 1：busybox 的 setsid 没有 -f，shell 退出得太快时 setsid 还没生效就会收到 SIGHUP（2026-12-07 实测）
        $ADB shell "killall -INT $BIN_NAME 2>/dev/null; sleep 1; setsid nohup $BIN push > $REMOTE_LOG 2>&1 < /dev/null & sleep 1" < /dev/null
        sleep 2
        $ADB shell "pidof $BIN_NAME > /dev/null && echo '后台推流中（pid '\$(pidof $BIN_NAME)'）' || echo '没起来，看日志：'; tail -4 $REMOTE_LOG" < /dev/null ;;
    debug)
        shift
        ARGS=${*:-push}
        # 摄像头同一时间只能被一个进程打开：先停掉后台推流和上一次没退出的 gdbserver
        $ADB shell "killall -INT $BIN_NAME 2>/dev/null; killall gdbserver 2>/dev/null; sleep 1" < /dev/null
        # 调试用 sysroot：把板子上程序实际加载的库拉一份到 Mac，按板子上的路径摆放（已经拉过就跳过）。
        # 路径要和动态加载器报给 gdb 的一致（gdb 里 info sharedlibrary 看到的），比如 librga 报的是 /lib/ 不是 /usr/lib/
        # 不用 SDK 的 sysroot：SDK 的 libc 是 2.38、板子是 2.37，MPP / FFmpeg 6 也不在里面，gdb 会对不上地址、调用栈看不全
        # 板子刷机或换了 MPP / FFmpeg 后，删掉这个目录重新拉
        if [ ! -d "$DEBUG_SYSROOT" ]; then
            echo "第一次调试：拉板子上的库到 $DEBUG_SYSROOT"
            for f in /lib/ld-linux-aarch64.so.1 /lib/libc.so.6 /lib/libm.so.6 /lib/libgcc_s.so.1 \
                     /lib/libstdc++.so.6 /lib/librga.so.2 /lib/libz.so.1 \
                     /userdata/mpp_build/lib/librockchip_mpp.so.1 \
                     /userdata/ffmpeg6/lib/libavformat.so.60 /userdata/ffmpeg6/lib/libavcodec.so.60 \
                     /userdata/ffmpeg6/lib/libavutil.so.58 /userdata/ffmpeg6/lib/libswresample.so.4; do
                mkdir -p "$DEBUG_SYSROOT$(dirname $f)"
                $ADB pull "$f" "$DEBUG_SYSROOT$f" >/dev/null 2>&1 || exit 1
            done
        fi
        # adb forward：Mac 的 localhost:2345 → 板子的 2345，走 USB，不需要知道板子 IP
        $ADB forward tcp:$GDB_PORT tcp:$GDB_PORT >/dev/null || exit 1
        # 和 start 一样要 setsid nohup + sleep 1，否则 adb shell 退出时 gdbserver 会被 SIGHUP 杀掉
        $ADB shell "setsid nohup gdbserver :$GDB_PORT $BIN $ARGS > /tmp/gdbserver.log 2>&1 < /dev/null & sleep 1" < /dev/null
        $ADB shell "pidof gdbserver > /dev/null && echo 'gdbserver 已启动，等 CLion 连 localhost:$GDB_PORT（程序输出在板子 /tmp/gdbserver.log）' || { echo 'gdbserver 没起来：'; cat /tmp/gdbserver.log; }" < /dev/null ;;
    *) exec $ADB shell "$BIN $*" < /dev/null ;;
esac
