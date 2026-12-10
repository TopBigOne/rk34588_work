#!/bin/sh
# 把 Day 6 内存配置播放器装成板子桌面（正点原子 systemui）第 2 页上的 "BufferTest" 图标，以后不用电脑也能点开。
# 走 USB（adb），不需要板子 IP。改了代码以后再跑一次就是更新。
# 用法：./install_app_on_board_with_mac.sh
#
# 板子的桌面（2026-11-17 day7 实测）：开机脚本 /etc/init.d/S50systemui 启动 /opt/ui/systemui（正点原子用 Qt 写的桌面），
#   它启动时读 /opt/ui/src/ATK-DLRK3588/apk1~3.cfg：apk1 = 第 1 页，apk2 = 第 2 页，apk3 = 底部 Dock（只放得下 4 个，已满）。
#   每行一个 app：appicons/<图标>.png <显示名> <程序名>，图标在 /opt/ui/src/appicons/，程序在 /opt/ui/src/apps/<程序名>
#
# 做的事情：
#   1. 编译
#   2. 程序、启动脚本、图标 → 板子 /userdata/apps/buffertest/（/userdata 重启不会清空；/tmp 会）；
#      默认播放的视频不在板子上时提醒一下
#   3. 登记到 systemui：图标拷进 appicons/，apps/buffertest 软链接到启动脚本，apk2.cfg 加一行（改之前备份一次）
#   4. 重启 systemui，让它重新读 apk2.cfg（只重启 systemui，不动 weston）
#
# 点图标启动以后会**带声音**播放（和从电脑运行一样）。只想看画面就从电脑用 run_on_board_with_mac.sh ... --no-audio。
#
# 图标 assets/buffertest_icon.png 是从 assets/buffertest_icon_source.svg 用无头 Chrome 渲染的（256×256，透明背景）：
#   "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless --disable-gpu --hide-scrollbars \
#     --default-background-color=00000000 --window-size=256,256 \
#     --screenshot="$PWD/assets/buffertest_icon.png" "file://$PWD/assets/buffertest_icon_source.svg"
#
# 卸载：
#   adb shell "cd /opt/ui/src && sed -i '/ buffertest\$/d' ATK-DLRK3588/apk2.cfg && rm -f apps/buffertest appicons/buffertest.png && rm -rf /userdata/apps/buffertest"

BIN_NAME=day6_malloc_mpp_buffer_type
BUILD_DIR=cmake-build-rk3588-debug
BOARD_APP_DIR=/userdata/apps/buffertest
DEFAULT_MEDIA_PATH=/data/av/jar/jar_1.mp4   # 和 board/start_buffertest.sh 的 DEFAULT_MEDIA_PATH 一样
SYSTEMUI_DIR=/opt/ui/src
SYSTEMUI_PAGE_CONFIG=$SYSTEMUI_DIR/ATK-DLRK3588/apk2.cfg
SYSTEMUI_APP_NAME=buffertest        # systemui 里的程序名：apps/ 下的文件名、appicons/ 下的图标名都用它
SYSTEMUI_DISPLAY_NAME=BufferTest    # 图标下面显示的名字（cfg 用空格分列，名字里不能有空格）

cd "$(dirname "$0")" || exit 1

ADB=adb
if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "找不到 adb：请把 adb 加到 PATH 里" >&2
    exit 1
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

# 第 1 步 编译（用 CLion 自带的 cmake：Homebrew 的 cmake 重新配置会让 AutoMoc 失败）
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$CMAKE" -S . -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja \
        -DCMAKE_BUILD_TYPE=Debug -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake || exit 1
fi
"$CMAKE" --build "$BUILD_DIR" --target "$BIN_NAME" || exit 1

$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi

# 第 2 步 推程序、启动脚本、图标。先停掉正在跑的旧版本（[/] 写法让 pkill 不匹配到 adb shell 自己这条命令）
$ADB shell "pkill -f '[/]userdata/apps/buffertest/$BIN_NAME'; mkdir -p $BOARD_APP_DIR" < /dev/null
$ADB push "$BUILD_DIR/$BIN_NAME" "$BOARD_APP_DIR/" >/dev/null || exit 1
$ADB push board/start_buffertest.sh "$BOARD_APP_DIR/" >/dev/null || exit 1
$ADB push assets/buffertest_icon.png "$BOARD_APP_DIR/" >/dev/null || exit 1
$ADB shell "chmod +x $BOARD_APP_DIR/$BIN_NAME $BOARD_APP_DIR/start_buffertest.sh" < /dev/null || exit 1
MEDIA_STATE=$($ADB shell "test -f $DEFAULT_MEDIA_PATH && echo yes || echo no" < /dev/null | tr -d '\r')
if [ "$MEDIA_STATE" != "yes" ]; then
    echo "提醒：板子上没有默认视频 ${DEFAULT_MEDIA_PATH}，点图标后会提示打不开文件" >&2
fi

# 第 3 步 登记到 systemui。apk2.cfg 第一次改之前备份；已经有这一行就不重复加
$ADB shell "
    cp $BOARD_APP_DIR/buffertest_icon.png $SYSTEMUI_DIR/appicons/$SYSTEMUI_APP_NAME.png &&
    ln -sf $BOARD_APP_DIR/start_buffertest.sh $SYSTEMUI_DIR/apps/$SYSTEMUI_APP_NAME &&
    { [ -f $SYSTEMUI_PAGE_CONFIG.bak_before_buffertest ] || cp -p $SYSTEMUI_PAGE_CONFIG $SYSTEMUI_PAGE_CONFIG.bak_before_buffertest; } &&
    { grep -q ' $SYSTEMUI_APP_NAME\$' $SYSTEMUI_PAGE_CONFIG ||
      echo 'appicons/$SYSTEMUI_APP_NAME.png $SYSTEMUI_DISPLAY_NAME $SYSTEMUI_APP_NAME' >> $SYSTEMUI_PAGE_CONFIG; }
" < /dev/null || exit 1

# 第 4 步 重启 systemui（sysvolume 是它带起来的音量条，一起重启）
echo "=== 重启 systemui（板子桌面会刷新一下） ==="
$ADB shell "killall systemui sysvolume 2>/dev/null; sleep 0.5; setsid /etc/init.d/S50systemui start > /dev/null 2>&1" < /dev/null
sleep 3
SYSTEMUI_PID=$($ADB shell "pidof systemui" < /dev/null | tr -d '\r')
if [ -n "$SYSTEMUI_PID" ]; then
    echo "=== 装好了：板子桌面第 2 页上有 BufferTest 图标，点它启动；日志：adb shell cat $BOARD_APP_DIR/buffertest.log ==="
else
    echo "systemui 没起来，在板子上执行 /etc/init.d/S50systemui start 或重启板子" >&2
    exit 1
fi
