#!/bin/sh
# 没网线时的板上自测：假 IPC 和 n8_onvif 都在板子上，Probe 用定向单播发到 127.0.0.1:3702（板子的 lo 没有组播标志，组播发不出去）。
# 不拉流（板子上没有 RTSP 服务），只验证 发现 → 时钟 → Media 地址 → Profiles → StreamUri 和 WS-Security 鉴权。
# 用法：./test_on_board_loopback.sh（先跑过一次 run_on_board_with_mac.sh 把程序推上去）
REMOTE_DIR=/tmp/CLion/run
ADB=${ADB:-adb}
[ -n "$ADB_SERIAL" ] && ADB="$ADB -s $ADB_SERIAL"
exec $ADB shell "cd $REMOTE_DIR; export NO_COLOR=1
pkill fake_onvif_device; ./fake_onvif_device --run-seconds 30 --clock-offset-seconds 3600 > /tmp/n8_fake.log 2>&1 &
sleep 1
echo '### m1 组播（板子没网线，预期发不出去）'; ./n8_onvif m1 --wait-ms 500; echo \"退出码 \$?\"
echo '### m1 定向 Probe 到 127.0.0.1'; ./n8_onvif m1 --target 127.0.0.1 --wait-ms 1000; echo \"退出码 \$?\"
echo '### m2（假 IPC 时钟快 1 小时）'; ./n8_onvif m2 --target 127.0.0.1 --wait-ms 1000 --no-stream; echo \"退出码 \$?\"
echo '### m2 密码错'; ./n8_onvif m2 --target 127.0.0.1 --wait-ms 1000 --no-stream --password wrong; echo \"退出码 \$?\"
cat /userdata/av/n8_discovered_channels.conf
pkill -INT fake_onvif_device; sleep 0.5; echo '### 假 IPC 日志'; cat /tmp/n8_fake.log" < /dev/null
