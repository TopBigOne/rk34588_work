cmake_minimum_required(VERSION 3.20)
project(n8_onvif CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 依赖：libxml2（解析 SOAP 响应）、OpenSSL libcrypto（SHA1、Base64、随机数）、FFmpeg（拉 RTSP 检查地址能用）。
# 不用 libcurl：板子根文件系统里没有 libcurl.so（2026-11-29 实测），HTTP POST 手写（src/net/http_post_client）
find_package(PkgConfig REQUIRED)
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    pkg_check_modules(N8_DEPS REQUIRED IMPORTED_TARGET libxml-2.0 libcrypto libavformat libavcodec libavutil)
    # 板子 glibc 2.37、sysroot 2.38：C++20 下 sscanf / strtol 会绑到 __isoc23_*@GLIBC_2.38，板子上跑不了
    add_compile_options(-include /Users/dev/rk-toolchain/glibc237_compat.h)
else ()
    # Mac：FFmpeg 4.4 和 Homebrew 的 OpenSSL 3 用 pkg-config 找，libxml2 用系统 SDK 里的
    set(ENV{PKG_CONFIG_PATH} "/usr/local/ffmpeg/4.4/lib/pkgconfig:/opt/homebrew/opt/openssl@3/lib/pkgconfig")
    pkg_check_modules(N8_DEPS REQUIRED IMPORTED_TARGET libcrypto libavformat libavcodec libavutil)
    find_package(LibXml2 REQUIRED)
endif ()

add_library(n8_core STATIC
        src/common/log.h
        src/common/time_utils.h
        src/common/stop_signal.h
        src/net/http_post_client.h
        src/net/http_post_client.cpp
        src/onvif/ws_security_token.h
        src/onvif/ws_security_token.cpp
        src/onvif/onvif_xml.h
        src/onvif/onvif_xml.cpp
        src/onvif/ws_discovery_client.h
        src/onvif/ws_discovery_client.cpp
        src/onvif/onvif_media_client.h
        src/onvif/onvif_media_client.cpp)
target_include_directories(n8_core PUBLIC src)
target_link_libraries(n8_core PUBLIC PkgConfig::N8_DEPS)
if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    target_link_libraries(n8_core PUBLIC LibXml2::LibXml2)
endif ()

add_executable(n8_onvif
        src/main.cpp
        src/stream/rtsp_stream_probe.h
        src/stream/rtsp_stream_probe.cpp
        src/app/app_config.h
        src/app/m1_discover_devices.h
        src/app/m1_discover_devices.cpp
        src/app/m2_get_stream_uris.h
        src/app/m2_get_stream_uris.cpp)
target_link_libraries(n8_onvif PRIVATE n8_core)

# 测试用的假 ONVIF 摄像头：Mac 和板子都编（板子上没网线时在回环上自测）
add_executable(fake_onvif_device tools/fake_onvif_device.cpp)
target_link_libraries(fake_onvif_device PRIVATE n8_core)

if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    add_executable(n8_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n8_mac_tests PRIVATE n8_core)
endif ()

foreach (targetName n8_core n8_onvif fake_onvif_device)
    target_compile_options(${targetName} PRIVATE -Wall -Wextra -Wshadow)
endforeach ()
