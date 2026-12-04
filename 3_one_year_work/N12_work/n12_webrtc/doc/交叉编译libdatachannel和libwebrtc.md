# 交叉编译 libdatachannel 和 libwebrtc（给 RK3588 板子用）

> 2026-11-29 整理。
> 标注约定：**实测** = 这次在本机真的跑过，数字是输出里看到的；**已核对** = 亲眼看过源码 / 文件；**推断** = 没验证过。
> 结论先说：**N12 用 libdatachannel**，已经编好、推到板子上了（第 1 节）。libwebrtc 这次**没有编**，第 2 节只是路线和要踩的坑，给以后真要用时参考。

## 0. 两个库是什么关系

| | libdatachannel | libwebrtc（Google WebRTC） |
|---|---|---|
| 是什么 | 一个独立的 C++ 库，只实现 WebRTC 的**传输**部分：ICE、DTLS、SRTP、SCTP（DataChannel），RTP 打包和几个 RTCP 处理器 | Chrome 里 WebRTC 的完整实现：传输 + 音视频采集、编解码、抖动缓冲、拥塞控制（GCC）、回声消除…… |
| 编解码 | **不带**。H.264 由我们自己用 MPP 编好，交给它打包发送 | 自带（VP8/VP9/AV1；H.264 要另开 `rtc_use_h264`），接硬件编码器要自己写 `VideoEncoder` 适配 |
| 构建系统 | CMake，能直接用我们现有的 `rk3588-toolchain.cmake` | gn + ninja + depot_tools，用自带的 clang 和 Debian sysroot，**不用**我们的 gcc 工具链 |
| 体积（arm64） | `libdatachannel.so` 3.9 MB（实测） | 静态库 `libwebrtc.a` 几百 MB（推断） |
| N12 里起什么作用 | 板子上的 WebRTC 发送端 | 只当**阅读材料**：看 Chrome（接收端）收到丢包后怎么发 NACK/PLI、抖动缓冲怎么调延迟 |

N12 要学的是“WebRTC 比 RTSP 多做了什么”（信令 → ICE → DTLS → SRTP，丢包时的 NACK/PLI），编码交给 MPP，所以只需要传输部分，libdatachannel 正好够用。

---

## 1. libdatachannel：Mac 上用 RK3588 工具链交叉编译（实测通过）

### 1.1 环境

| 项目 | 值 | 来源 |
|---|---|---|
| 版本 | v0.24.9（2026-11-29 GitHub 上最新的 tag） | 实测 `git ls-remote --tags` |
| 子模块 | libjuice v1.7.6（ICE）、libsrtp（SRTP）、usrsctp（SCTP，DataChannel 用）、plog（日志）、nlohmann json | 实测 `git submodule status` |
| 编译器 | 正点原子 gcc 10.4（`aarch64-buildroot-linux-gnu-gcc`）。Mac 上调用的是 `/Users/dev/rk-toolchain/mac-bin/` 里的转发脚本，实际在 OrbStack 的 rk-dev 里跑 | 已核对 `mac-bin/aarch64-buildroot-linux-gnu-gcc` |
| 工具链文件 | `/Users/dev/rk-toolchain/rk3588-toolchain.cmake`（和 N0 等工程用的同一个） | 已核对 |
| TLS | sysroot 里的 OpenSSL 1.1.1l（CMake 输出 `Found OpenSSL ... found version "1.1.1l"`）；板子 `/usr/lib/libssl.so.1.1` 也有 | 实测 |
| cmake / ninja | CLion 自带的那两个 | 已核对 |

### 1.2 一条命令

脚本：`claude_reference/第30周_N12_M1_WebRTC信令和连通/tools/build_libdatachannel_for_board.sh`

```bash
cd claude_reference/第30周_N12_M1_WebRTC信令和连通/tools
./build_libdatachannel_for_board.sh      # 源码不存在会自动 clone 到 /Users/dev/Documents/AV/third_lib/libdatachannel
./push_libdatachannel_to_board.sh        # adb push 到板子 /userdata/libdatachannel/lib，并建 SONAME 软链接
```

脚本做的 4 步：

1. **拉源码**：`git clone --depth 1 --branch v0.24.9 --recurse-submodules --shallow-submodules`。`--depth 1` 只拉这个 tag 的一层，不拉历史。
2. **配置**（关键参数）：

   | 参数 | 作用 |
   |---|---|
   | `-DCMAKE_TOOLCHAIN_FILE=.../rk3588-toolchain.cmake` | 用 RK3588 的 gcc 和 sysroot |
   | `-DCMAKE_BUILD_TYPE=Release` | 优化编译 |
   | `-DNO_EXAMPLES=ON -DNO_TESTS=ON` | 不编例子和测试，省时间 |
   | `-DUSE_NICE=OFF` | ICE 用自带的 libjuice，不用 libnice（libnice 依赖 glib） |
   | `-DUSE_GNUTLS=OFF -DUSE_MBEDTLS=OFF` | TLS 用 OpenSSL（sysroot 里有） |
   | `-DCMAKE_C_FLAGS / CMAKE_CXX_FLAGS = -include /Users/dev/rk-toolchain/glibc237_compat.h` | **必须加**，见 1.4 |
   | `-DCMAKE_INSTALL_PREFIX=/Users/dev/rk-toolchain/libdatachannel-rk3588` | 头文件和 .so 装到这里，我们的工程从这里找 |

3. **编译、安装**：`cmake --build -j8`，`cmake --install`。
4. **检查 glibc 符号版本**：`objdump -T` 里不能出现 `GLIBC_2.38` 及以上。

### 1.3 实测结果（2026-11-29）

| 项目 | 结果 |
|---|---|
| 下载量 | 源码目录 168 MB，其中 `.git` 71 MB、`deps/json` 19 MB、`deps/libsrtp` 11 MB、`deps/usrsctp` 6.3 MB（`du -sh`）。实际网络流量没单独测，推断和这个数差不多 |
| 编译用时 | 从配置到安装 **61 秒**（`date +%s` 前后相减，包括 rk-dev 转发的开销） |
| 警告 | 编译日志里 `warning:` **0 条** |
| 产物 | `lib/libdatachannel.so.0.24.9`，4054784 字节；SONAME `libdatachannel.so.0.24` |
| 依赖 | `libssl.so.1.1`、`libcrypto.so.1.1`、`libstdc++.so.6`、`libm.so.6`、`libgcc_s.so.1`、`libc.so.6`（`readelf -d`）；libjuice、libsrtp、usrsctp 都静态链接进去了 |
| glibc | 最高 `GLIBC_2.34`，板子 2.37 能跑 |
| 推到板子 | `/userdata/libdatachannel/lib/`，`libdatachannel.so → .so.0.24 → .so.0.24.9` |

### 1.4 踩到的坑：GLIBC_2.38

第一次没加兼容头，`objdump -T` 查出：

```
(GLIBC_2.38) __isoc23_strtoul
(GLIBC_2.38) __isoc23_strtol
```

原因：sysroot 的 glibc 头文件是 2.38，在 `_GNU_SOURCE`（g++ 默认打开）下，`strtol` / `strtoul` 会被重定向成 C23 版本 `__isoc23_strtol`，这个符号 2.38 才有；板子是 2.37，运行时会报 `GLIBC_2.38 not found`。

解决：每个源文件最前面强制包含 `/Users/dev/rk-toolchain/glibc237_compat.h`，它把 `__GLIBC_USE_C2X_STRTOL` 定义成 0，函数就绑回老版本。N4 用 C++20 时遇到的是同一个问题（`strtoll`/`sscanf`）。

### 1.5 我们的工程怎么链接它

```cmake
set(LIBDATACHANNEL_ROOT /Users/dev/rk-toolchain/libdatachannel-rk3588)
# SYSTEM：libdatachannel 自己的头文件在 -Wshadow 下有几十条警告（frameinfo.hpp、rtppacketizer.hpp），不算我们的
target_include_directories(n12_webrtc SYSTEM PRIVATE ${LIBDATACHANNEL_ROOT}/include)
target_link_libraries(n12_webrtc PRIVATE ${LIBDATACHANNEL_ROOT}/lib/libdatachannel.so)
# 运行时先去这两个目录找库：自己编的 MPP、自己编的 libdatachannel
target_link_options(n12_webrtc PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib:/userdata/libdatachannel/lib")
```

实测（2026-11-29）：板子上 `n12_webrtc m0` 能加载这个库，并生成 offer。

工具链文件里设置了 `CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY`，`find_package(LibDataChannel)` 只会在 sysroot 里找，找不到装在 sysroot 外面的这份，所以直接写绝对路径（推断：也可以把安装目录加进 `CMAKE_FIND_ROOT_PATH`）。

### 1.6 Mac 本机版（只给 Mac 上的自测用）

同一份源码再编一份 Mac 的，让 `n12_webrtc` 和测试接收端能在 Mac 上跑（`test_on_mac.sh`）。TLS 用 Homebrew 的 OpenSSL 3：

```bash
cd /Users/dev/Documents/AV/third_lib/libdatachannel
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DNO_EXAMPLES=ON -DNO_TESTS=ON \
    -DOPENSSL_ROOT_DIR=/opt/homebrew/opt/openssl@3 \
    -DCMAKE_INSTALL_PREFIX=/Users/dev/Documents/AV/third_lib/libdatachannel/install-mac -B build-mac
cmake --build build-mac -j8 && cmake --install build-mac
```

实测 15 秒编完（cmake、ninja 用 CLion 自带的）。工程的 CMakeLists.txt 不是交叉编译时，就用 `install-mac` 这份。

### 1.7 以后换版本

`LIBDATACHANNEL_TAG=v0.xx.y SRC_DIR=/另一个目录 ./build_libdatachannel_for_board.sh`。要注意的：
- 如果新版本要求 OpenSSL 3，sysroot 的 1.1.1 就不行了，改成 `-DUSE_MBEDTLS=ON`（sysroot 里有没有 mbedtls：未核对）。
- 头文件里的类名、构造参数可能变（例如 `H264RtpPacketizer` 的旧构造函数在 v0.24 里已经标了 `[[deprecated]]`），以 `include/rtc/*.hpp` 和 `examples/streamer` 为准。

---

## 2. libwebrtc：怎么给 RK3588 编（没有实际编，全部是路线）

### 2.1 本机已有的东西（已核对）

| 项目 | 值 |
|---|---|
| 源码 | `/Users/dev/Documents/AV/webRtc/src`，15 GB，`src` 在 `bba9777`（`call/version.cc`：`WebRTC source stamp 2025-10-17`），这份就是用户说的 m140 |
| `.gclient` | `target_os = ["android", "mac"]`：**只拉了 Android 和 Mac 的依赖**，Linux 的没有 |
| 已经编过的 | Mac arm64 debug（`../compile_in_mac_m4.md`）、Android（`../ubuntu_android_build_webrtc.md`，产物 `libwebrtc_m140.aar`） |
| depot_tools | `/Users/dev/depot_tools`，不在 PATH 里 |
| clang | `third_party/llvm-build/Release+Asserts/bin/clang`（这份 checkout 自带的 clang，Mac 版） |

### 2.2 为什么不能像 libdatachannel 那样直接用我们的工具链

| 问题 | 说明 | 依据 |
|---|---|---|
| 构建系统不同 | libwebrtc 用 gn 生成 ninja 文件，不认 CMake 工具链文件；交叉编译 Linux 时用它自己的 `//build/toolchain/linux:clang_arm64` | 推断（Chromium 构建系统的通用做法） |
| 默认只支持 clang | `build/config/BUILDCONFIG.gn` 第 139 行：Linux arm64 下 `is_clang` 默认是 true。设成 false 改用 gcc 10.4 编，新版本基本编不过（推断） | 已核对 BUILDCONFIG.gn |
| 自带 libc++ | `build/config/c++/c++.gni` 第 17 行 `use_custom_libcxx = true`：libwebrtc 用的是它自己的 libc++（命名空间 `std::__Cr`），我们的程序用 gcc 的 libstdc++。两者的 `std::string`、`std::vector` 不是同一个类型，接口上一传 STL 对象就链接不上或崩溃 | 已核对 c++.gni；后果是推断 |
| sysroot 不同 | 它用自己下载的 Debian bullseye arm64 sysroot（`build/linux/sysroot_scripts/sysroots.json` 里有 `bullseye_arm64`），不用正点原子的 buildroot sysroot。bullseye 是 glibc 2.31，比板子 2.37 老，**glibc 方向是安全的**；它的 `reversion_glibc.py` 还会把符号版本压到 2.26 以下 | 已核对 sysroots.json、reversion_glibc.py 第 13 行 |
| 在 Mac 上编 Linux 目标 | Chromium 官方只支持在 Linux 主机上编 Linux 目标；Mac 主机 + `target_os="linux"` 不在官方支持范围里 | 推断 |
| MPP、RGA 头文件 | 在正点原子的 sysroot 里，不在 Debian sysroot 里。要把 MPP 硬编码接进 libwebrtc，得把这些头文件和 .so 另外拷进 Debian sysroot 或用 `include_dirs` 加进去 | 推断 |

### 2.3 推荐路线：在 rk-dev（x86_64 Ubuntu）里编

全部是**推断**，没跑过。

```bash
# 在 rk-dev 里（orb -m rk-dev）
# 第 1 步 装 depot_tools（Linux 版，不能和 Mac 共用，里面有平台相关的二进制）
git clone https://chromium.googlesource.com/chromium/tools/depot_tools.git ~/depot_tools
export PATH=~/depot_tools:$PATH

# 第 2 步 拉源码。不建议直接复用 Mac 的那份 checkout：
#   - .gclient 的 target_os 要加 "linux"，gclient sync 会下载 Linux 的 clang、gn、ninja、sysroot 等
#   - Mac 版的 clang、gn 二进制在 Linux 上不能运行
#   - /Users/dev 是 Mac 共享给 OrbStack 的目录，几十万个小文件的 IO 很慢
mkdir ~/webrtc_linux && cd ~/webrtc_linux
fetch --nohooks webrtc
cd src
git checkout bba9777ce35d593faf93067b06b487870b35f68e   # 和 Mac 那份同一个提交，方便对照着读
gclient sync -D

# 第 3 步 下载 Debian bullseye arm64 sysroot（放到 build/linux/debian_bullseye_arm64-sysroot）
build/linux/sysroot_scripts/install-sysroot.py --arch=arm64

# 第 4 步 生成配置
gn gen out/linux_arm64_release --args='
  target_os="linux"
  target_cpu="arm64"
  is_debug=false
  rtc_include_tests=false
  rtc_build_examples=false
  rtc_use_h264=true
  use_rtti=true
  treat_warnings_as_errors=false
'

# 第 5 步 只编库
ninja -C out/linux_arm64_release webrtc       # 产物 out/linux_arm64_release/obj/libwebrtc.a
```

### 2.4 编好以后怎么用到板子上（推断）

两种做法，选一种：

1. **程序也用 libwebrtc 的 clang + libc++ 编**：把 N12 的程序写成 gn target 放进 webrtc 源码树，或者 CMake 里把编译器指到 `third_party/llvm-build/Release+Asserts/bin/clang++`、sysroot 指到 Debian bullseye arm64、include 加上 `buildtools/third_party/libc++` 并定义 `_LIBCPP_ABI_NAMESPACE=__Cr`。MPP 的头文件和 `librockchip_mpp.so` 另外加进去。
2. **gn 参数加 `use_custom_libcxx=false`**，让 libwebrtc 用 sysroot 里的 libstdc++，这样我们的 gcc 程序可以链接它。但 c++.gni 第 26 行注释说“自带标准库已经不推荐”，Debian bullseye 的 libstdc++（gcc 10）和板子的 gcc 10.4 版本接近，**推断**能行，没试过。

另外，板子上用 libwebrtc 发 MPP 的 H.264，还得自己写一个 `webrtc::VideoEncoder` 的实现（把 `I420Buffer` / `NV12Buffer` 送进 MPP，再把码流包成 `EncodedImage`），或者绕开编码器、直接喂已编码帧。这部分的工作量比编库本身还大。

### 2.5 流量和磁盘（推断）

| 项目 | 估计 |
|---|---|
| 新 checkout（只要 linux） | 源码 + 依赖 + clang + Rust 工具链，十几 GB 级（本机 Mac + Android 那份是 15 GB，已核对 `du -sh`） |
| Debian arm64 sysroot | 压缩包几十 MB |
| 磁盘 | 源码 15～20 GB + 编译输出几 GB |
| 编译时间 | rk-dev 上编 `webrtc` 这个 target 几十分钟级 |

和 libdatachannel 比：流量大约几百倍，磁盘大约一百倍，编译时间也是几十倍。

### 2.6 为什么 N12 不用它

- N12 的重点是传输（信令、ICE、DTLS、SRTP、NACK/PLI），编码交给 MPP。libwebrtc 的价值在编解码、音频处理、拥塞控制这些上层模块，这几块在这个阶段都用不上。
- 上面第 2.4 节的 libc++ 和 `VideoEncoder` 适配，每一项都是好几天的工作量，而且和“学 MPP、学 WebRTC 协议”的主线关系不大。
- 本机的 Mac 版源码**已经够用来读**：例如 Chrome 接收端怎么判断丢包、什么时候发 NACK、什么时候放弃重传改发 PLI，可以看 `modules/video_coding/nack_requester.cc`（发 NACK）、`video/rtp_video_stream_receiver2.cc`（收 RTP、请求关键帧）、`modules/video_coding/timing/timing.cc`（接收端的播放延迟）。这三个文件都在本机源码里（已核对存在，内容还没读）。

---

## 3. 速查

```bash
# libdatachannel：编译 + 推到板子
claude_reference/第30周_N12_M1_WebRTC信令和连通/tools/build_libdatachannel_for_board.sh
claude_reference/第30周_N12_M1_WebRTC信令和连通/tools/push_libdatachannel_to_board.sh

# 检查 glibc 符号版本（最高不能超过 2.37）
/Users/dev/rk-toolchain/mac-bin/aarch64-buildroot-linux-gnu-objdump -T /Users/dev/rk-toolchain/libdatachannel-rk3588/lib/libdatachannel.so.0.24.9 \
    | grep -o "GLIBC_2\.[0-9]*" | sort -uV | tail -1

# 看依赖了哪些 .so
/Users/dev/rk-toolchain/mac-bin/aarch64-buildroot-linux-gnu-readelf -d /Users/dev/rk-toolchain/libdatachannel-rk3588/lib/libdatachannel.so.0.24.9 | grep NEEDED
```
