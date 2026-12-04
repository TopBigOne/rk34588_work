#!/bin/bash
# 在 Mac 上用 RK3588 交叉工具链编译 libdatachannel，装到 /Users/dev/rk-toolchain/libdatachannel-rk3588
# 用法：./build_libdatachannel_for_board.sh            （源码不存在时会自动 clone）
# 可选环境变量：LIBDATACHANNEL_TAG（默认 v0.24.9）、SRC_DIR、INSTALL_DIR
# 说明见 n12_webrtc/doc/交叉编译libdatachannel和libwebrtc.md
set -euo pipefail

LIBDATACHANNEL_TAG=${LIBDATACHANNEL_TAG:-v0.24.9}
SRC_DIR=${SRC_DIR:-/Users/dev/Documents/AV/third_lib/libdatachannel}
INSTALL_DIR=${INSTALL_DIR:-/Users/dev/rk-toolchain/libdatachannel-rk3588}
TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake
# 板子 glibc 2.37、sysroot 2.38：不加这个头，strtol/strtoul 会绑到 __isoc23_*@GLIBC_2.38
GLIBC_COMPAT_HEADER=/Users/dev/rk-toolchain/glibc237_compat.h
OBJDUMP=/Users/dev/rk-toolchain/mac-bin/aarch64-buildroot-linux-gnu-objdump
CMAKE=/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake
NINJA=/Applications/CLion.app/Contents/bin/ninja/mac/aarch64/ninja
BUILD_DIR="${SRC_DIR}/build-rk3588"

# 第 1 步 源码：只拉指定 tag 和子模块的最新一层（--depth 1），省流量
if [ ! -d "${SRC_DIR}/.git" ]; then
    git clone --depth 1 --branch "${LIBDATACHANNEL_TAG}" --recurse-submodules --shallow-submodules \
        https://github.com/paullouisageneau/libdatachannel.git "${SRC_DIR}"
fi

# 第 2 步 配置。不要例子和测试；ICE 用自带的 libjuice（不用 libnice）；TLS 用 sysroot 里的 OpenSSL 1.1.1
rm -rf "${BUILD_DIR}"
"${CMAKE}" -G Ninja -DCMAKE_MAKE_PROGRAM="${NINJA}" \
    -DCMAKE_TOOLCHAIN_FILE="${TOOLCHAIN_FILE}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DNO_EXAMPLES=ON -DNO_TESTS=ON -DUSE_NICE=OFF -DUSE_GNUTLS=OFF -DUSE_MBEDTLS=OFF \
    "-DCMAKE_C_FLAGS=-include ${GLIBC_COMPAT_HEADER}" \
    "-DCMAKE_CXX_FLAGS=-include ${GLIBC_COMPAT_HEADER}" \
    -DCMAKE_INSTALL_PREFIX="${INSTALL_DIR}" \
    -S "${SRC_DIR}" -B "${BUILD_DIR}"

# 第 3 步 编译、安装
"${CMAKE}" --build "${BUILD_DIR}" -j8
rm -rf "${INSTALL_DIR}"
"${CMAKE}" --install "${BUILD_DIR}"

# 第 4 步 检查：不能有板子 glibc 2.37 里没有的符号版本
SO_FILE=$(ls "${INSTALL_DIR}"/lib/libdatachannel.so.*.*.* | head -1)
if "${OBJDUMP}" -T "${SO_FILE}" | grep -E "GLIBC_2\.(3[89]|[4-9][0-9])"; then
    echo "上面这些符号需要 glibc >= 2.38，板子上运行会失败" >&2
    exit 1
fi
echo "==> 完成：${SO_FILE}"
"${OBJDUMP}" -T "${SO_FILE}" | grep -o "GLIBC_2\.[0-9]*" | sort -uV | tail -1
