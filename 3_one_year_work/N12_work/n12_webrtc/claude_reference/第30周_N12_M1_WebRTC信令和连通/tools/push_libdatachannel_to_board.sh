#!/bin/bash
# 把交叉编译好的 libdatachannel.so 经 USB（adb）推到板子 /userdata/libdatachannel/lib
# 程序用 rpath 指向这个目录，不用设置 LD_LIBRARY_PATH
set -euo pipefail

INSTALL_DIR=${INSTALL_DIR:-/Users/dev/rk-toolchain/libdatachannel-rk3588}
BOARD_LIB_DIR=/userdata/libdatachannel/lib
ADB=${ADB:-adb}
if [ -n "${ADB_SERIAL:-}" ]; then
    ADB="${ADB} -s ${ADB_SERIAL}"
fi

${ADB} get-state >/dev/null
${ADB} shell "mkdir -p ${BOARD_LIB_DIR}" </dev/null
SO_FILE=$(ls "${INSTALL_DIR}"/lib/libdatachannel.so.*.*.* | head -1)
SO_NAME=$(basename "${SO_FILE}")
${ADB} push "${SO_FILE}" "${BOARD_LIB_DIR}/" >/dev/null
# 程序记录的依赖名是 libdatachannel.so.0.24（SONAME），所以要建这个软链接
SONAME=$(echo "${SO_NAME}" | sed -E 's/^(libdatachannel\.so\.[0-9]+\.[0-9]+)\..*/\1/')
${ADB} shell "cd ${BOARD_LIB_DIR} && ln -sf ${SO_NAME} ${SONAME} && ln -sf ${SONAME} libdatachannel.so && ls -l" </dev/null
