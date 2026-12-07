# 在 CLion 里远程调试板子上的程序

> 2026-12-07 配好并验证：CLion 2026.2，板子 gdbserver 11.2。

## 1. 原理

```
Mac：CLion 自带的 gdb ──localhost:2345──> adb forward ──USB──> 板子：gdbserver :2345 cam_dual_stream_push push
```

- 程序在板子上运行，gdb 在 Mac 上运行，两边通过 gdbserver 协议通信。
- 端口由 `adb forward` 转到 USB 上，不需要知道板子的 IP，也不需要 ssh。
- gdb 读调试符号用的是 Mac 上 `cmake-build-rk3588-debug/cam_dual_stream_push`，它和推到板子上的是同一个文件。

## 2. 第一次用之前的准备

1. 用 CLion 打开本目录。CMake Profile 用 `RK3588-Debug`：
   - Build type 选 Debug；
   - CMake options 填 `-DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake`。
2. 右上角的运行配置下拉框里应该有 `RK3588远程调试` 和 `板子启动gdbserver` 两项。它们来自 `.run/` 目录。看不到的话，用 File → Reload All from Disk。
3. 调试推流（`push`）时，板子上的 ZLMediaKit 要先启动（见 `3_ZLMediaKit版本.md` 第 4 节），否则程序连不上 RTSP 服务器会直接退出。

## 3. 日常使用

1. 在源码里打断点。
2. 运行配置选 `RK3588远程调试`，点小虫子按钮（Debug）。
3. CLion 会先自动运行 `板子启动gdbserver`，也就是 `./run_on_board_with_mac.sh debug push`。它做这几件事：
   - 增量编译 Debug 版，推到板子的 `/tmp/CLion/run/`；
   - 停掉板子上正在跑的推流和上一次的 gdbserver（摄像头同一时间只能被一个进程打开）；
   - 第一次调试时，把板子上的库拉到 Mac 上（见第 4 节）；
   - `adb forward tcp:2345 tcp:2345`；
   - 在板子上 `gdbserver :2345 程序 push`，程序停在第一条指令等待连接。
4. CLion 连上后，程序还停在入口。按 **F9（Resume）**，它会运行到你的断点。
5. 调试结束时点红色方块（Stop），板子上的程序和 gdbserver 会一起退出。

看程序日志：程序输出不在 CLion 里，写在板子的 `/tmp/gdbserver.log`

```bash
adb shell tail -f /tmp/gdbserver.log
```

## 4. 调试用的 sysroot：`/Users/dev/rk-toolchain/board-sysroot`

gdb 要读到程序加载的每个 .so，才能算出库里的地址、显示完整的调用栈。这里没用 SDK 的 sysroot，因为：

- SDK 里的 libc 是 2.38，板子上是 2.37。gdb 会报 `.dynamic section ... is not at the expected address (wrong library or version mismatch?)`，进了 libc 的调用栈会看不准。
- SDK 里没有板子上自己编的 MPP（`/userdata/mpp_build/lib`）和 FFmpeg 6（`/userdata/ffmpeg6/lib`）。

所以 `debug` 子命令第一次运行时，会把板子上程序实际加载的 12 个库拉到这个目录。它们按板子上的路径存放，比如 `board-sysroot/lib/libc.so.6`、`board-sysroot/userdata/mpp_build/lib/librockchip_mpp.so.1`，大约 118 MB。

- 路径要和动态加载器报给 gdb 的一致，要看 gdb 里 `info sharedlibrary` 那一列。比如 librga 报的是 `/lib/librga.so.2`，不是 `/usr/lib/`。
- **板子刷机、或者重新编译了 MPP / FFmpeg 之后**，删掉这个目录：`rm -rf /Users/dev/rk-toolchain/board-sysroot`。下次调试会重新拉。
- 程序新链接了别的库时，要在 `run_on_board_with_mac.sh` 的 `debug` 分支里补上路径。
- 在 `info sharedlibrary` 里，库的 `Syms Read` 显示 `No` 是正常的：板子上的库都剥掉了调试信息。只要地址那一列有值，就说明对上了。

## 5. 两个运行配置的内容

| 配置 | 类型 | 关键设置 |
|---|---|---|
| `板子启动gdbserver` | Shell Script | 脚本 `run_on_board_with_mac.sh`，参数 `debug push`，解释器 `/bin/sh`，不在终端里运行（这样脚本跑完 CLion 才继续） |
| `RK3588远程调试` | Remote Debug | 'target remote' args：`localhost:2345`<br>Symbol file：`cmake-build-rk3588-debug/cam_dual_stream_push`<br>Sysroot：`/Users/dev/rk-toolchain/board-sysroot`<br>Debugger：Bundled GDB（和 Toolchains 里 RK3588-GDB 是同一个，CLion 自带的 gdb 支持 aarch64）<br>Before launch：先运行 `板子启动gdbserver` |

调试 `file` 模式：把 `板子启动gdbserver` 的参数改成例如 `debug file 30 /userdata/av/dbg.h264`。

## 6. 不用 CLion，用命令行调

```bash
./run_on_board_with_mac.sh debug push
/Applications/CLion.app/Contents/bin/gdb/mac/aarch64/bin/gdb -nx \
  -ex "set sysroot /Users/dev/rk-toolchain/board-sysroot" \
  -ex "file cmake-build-rk3588-debug/cam_dual_stream_push" \
  -ex "target remote localhost:2345" \
  -ex "break resizeNv12ByRga" -ex "continue"
```

2026-12-07 实测：断点停在 `rga_resizer.cpp:28`，调用栈 `resizeNv12ByRga ← runDualStreamPush (dual_stream_push.cpp:137) ← main`，12 个库全部对上了地址。

## 7. 常见问题

| 现象 | 原因 / 解决 |
|---|---|
| `gdbserver 没起来` | 看脚本打印出来的 `/tmp/gdbserver.log`。常见原因是 2345 端口还被上一次的 gdbserver 占着：`adb shell killall gdbserver` |
| CLion 报连不上 `localhost:2345` | adb 重新插拔后转发会失效。重新运行一次调试，脚本会重新 `adb forward`；或者手动执行 `adb forward tcp:2345 tcp:2345` |
| 断点是空心的、停不住 | Profile 不是 Debug，或者板子上的程序和 `cmake-build-rk3588-debug` 里的不是同一个文件。重新运行一次调试，脚本会重新编译、推送 |
| 程序一运行就退出，日志里写着 `Connection refused` | 板子上的 ZLMediaKit 没启动 |
| 打开摄像头失败（设备忙） | 后台还有别的进程占着 `/dev/video22`。脚本会先 `killall -INT cam_dual_stream_push`；如果是别的程序（比如 GStreamer）占着，要手动停掉 |
| 进了库函数的调用栈显示 `??` | sysroot 里的库和板子上的对不上，删掉 `board-sysroot` 重新拉 |
