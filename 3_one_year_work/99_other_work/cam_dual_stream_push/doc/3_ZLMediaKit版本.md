# 推流目标：ZLMediaKit 的版本和编译方式

> 2026-12-07 记录。本程序推流的目标服务器是板子上运行的 ZLMediaKit `MediaServer`。

## 1. 先说清楚：本程序不链接 ZLMediaKit

`cam_dual_stream_push` 只用 FFmpeg 6 的 libavformat 推**标准 RTSP**（ANNOUNCE / SETUP / RECORD，RTP 走 TCP），没有链接 ZLMediaKit 的任何库。ZLMediaKit 是另外运行的服务器进程。换成 SRS、mediaMTX 等支持 RTSP 推流的服务器，只需要改 `src/app/app_config.h` 里的 `kMainUrl` / `kSubUrl`。

下面记录的是 2026-12-07 联调时板子上那个 ZLMediaKit 的版本，出了问题可以按这个版本复现。

## 2. 源码版本

| 项 | 值 |
|---|---|
| 源码位置（Mac） | `/Users/dev/Documents/AV/third_lib/ZLMediaKit` |
| 分支 | `master` |
| 编译用的提交 | **`44c2b03`**（`44c2b033`，2026-12-07 11:43:18 +0800，`fix(videostack): 校验 span 范围并修正间距/key 冲突 (#4891)`） |
| 核对方法 | 板子上 MediaServer 启动日志第一行：`ZLMediaKit(git hash:44c2b03/2026-12-07T11:43:18+08:00,branch:master,...)`（`/userdata/zlm/log/2026-12-07_00.log`，当天所有启动记录都是这个 hash） |
| 之后的本地提交 | `e78e85b 添加打开脚本`：只加了 `open_with_vccode.sh`，没改源码，不影响编出来的程序 |

子模块（`git submodule status`）：

| 子模块 | 提交 |
|---|---|
| `3rdpart/ZLToolKit` | `d7d6012`（4.0-688） |
| `3rdpart/media-server` | `21c4451`（v1.0.0-223） |
| `3rdpart/jsoncpp` | `ca98c98`（1.9.0-239） |
| `3rdpart/pybind11` | `ed5057d`（v3.0.0，本次编译没用到） |
| `www/webassist` | `6689195` |

## 3. 怎么编的（交叉编译到 RK3588）

完整步骤在 ZLMediaKit 仓库的 `BUILD_RK3588.md`，这里只记关键点：

| 项 | 值 |
|---|---|
| 编译机 | OrbStack 虚拟机 `rk-dev`（Ubuntu 22.04 amd64） |
| 工具链 | `/opt/atk-dlrk3588-toolchain`（正点原子 Buildroot SDK，GCC 10.4，sysroot 里是 glibc 2.38、OpenSSL 1.1.1l） |
| CMake 参数 | `-DCMAKE_TOOLCHAIN_FILE=.../toolchainfile.cmake -DCMAKE_BUILD_TYPE=Release -DCCACHE_FOUND=OFF -DENABLE_OBJCOPY=OFF -DENABLE_TESTS=OFF` |
| 编译选项 | `-O3 -g0 -include glibc237_compat.h`（板子的 glibc 是 2.37，比 SDK 的老；兼容头把 `__isoc23_*`、`fmod@GLIBC_2.38` 换回旧版本符号，产物最高只依赖 GLIBC_2.34） |
| WebRTC 依赖 | libsrtp **v2.6.0**（和本地 Google WebRTC 源码 `third_party/libsrtp` 是同一个提交 `fd08747`），静态链接，带 `-fPIC` |
| 没开的功能 | WebRTC DataChannel（sysroot 里没有 usrsctp）、FFmpeg 转码、VideoStack、Python 插件 |
| 产物 | `MediaServer`，约 12 MB，aarch64，动态依赖只有板子自带的 libssl/libcrypto 1.1、libstdc++、glibc |

## 4. 板子上的部署

| 项 | 值 |
|---|---|
| 目录 | `/userdata/zlm/`（`MediaServer`、`config.ini`、`default.pem`、`www/`） |
| HTTP 端口 | **8080**（板子的 80 被 nginx 占了，`config.ini` 里 `[http] port` 改成了 8080） |
| 其他端口 | RTSP 554、RTMP 1935、HTTPS 443、RTP 10000、WebRTC 8000、SRT 9000（默认值没改） |
| API secret | 首次启动自动生成，写在 `/userdata/zlm/config.ini` 的 `[api] secret` |

启动：要用 `setsid`，否则 adb shell 退出时守护进程（父进程）会收到 SIGHUP 退出（2026-12-07 实测）

```bash
adb shell 'cd /userdata/zlm && setsid ./MediaServer -d < /dev/null > /dev/null 2>&1 & sleep 3; pidof MediaServer'
```

正常时 `pidof` 会打印两个 pid：一个是守护进程，子进程退出后它会重新拉起；另一个是真正干活的子进程。

停止：`adb shell 'killall MediaServer'`。注意：**不要用 `pkill -f "MediaServer -d"`**，它会匹配到 adb shell 自己的命令行，把 adb shell 也一起杀掉。

## 5. 和本程序相关的 ZLM 行为（联调时看到的）

- 推流端断开后，ZLM 不会马上删掉这路流，默认还会保留 15 秒（`config.ini` 里的 `continue_push_ms`）。所以本程序退出后，马上拉流可能还能拿到 SDP。确认程序真的在运行要看 `pidof cam_dual_stream_push`，不要只靠 ffprobe 能连上。
- ZLM 被停掉时，本程序会在下一帧报 `Broken pipe`，然后关掉两路推流并退出。2026-12-07 21:53 实测：推了 4046 帧时 ZLM 收到 SIGTERM，程序正常收尾，没有崩溃。
