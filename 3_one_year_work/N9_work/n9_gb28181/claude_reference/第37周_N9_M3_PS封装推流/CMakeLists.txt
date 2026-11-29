cmake_minimum_required(VERSION 3.20)
project(n9_gb28181 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 板子：工具链文件把 PKG_CONFIG_LIBDIR 指到 sysroot（OpenSSL 1.1 的 libcrypto）。
# Mac：构建前 export PKG_CONFIG_PATH=/opt/homebrew/opt/openssl@3/lib/pkgconfig
find_package(PkgConfig REQUIRED)
pkg_check_modules(CRYPTO REQUIRED IMPORTED_TARGET libcrypto)
find_package(Threads REQUIRED)

# 全部不依赖 MPP / RGA：Mac 上也能编、能跑（摄像头已拆，M3c 也用文件源，所以不链 rockchip_mpp）
add_library(n9_core STATIC
        src/common/md5_hex.cpp
        src/sip/sip_message.cpp
        src/sip/sip_udp_transport.cpp
        src/sip/sip_digest_auth.cpp
        src/gb28181/manscdp_xml.cpp
        src/gb28181/sdp_offer.cpp
        src/gb28181/gb_device_session.cpp
        src/source/h264_nal_utils.cpp
        src/source/file_access_unit_source.cpp
        src/source/annexb_frame_builder.cpp
        src/ps/ps_muxer.cpp
        src/rtp/rtp_header.cpp
        src/rtp/rtp_ps_sender.cpp
        src/sink/ps_file_writer.cpp
        src/pipeline/media_push_session.cpp)
target_include_directories(n9_core PUBLIC src)
target_link_libraries(n9_core PUBLIC PkgConfig::CRYPTO Threads::Threads)
target_compile_options(n9_core PUBLIC -Wall -Wextra -Wshadow)

add_executable(n9_gb28181
        src/main.cpp
        src/app/m2_register_keepalive.cpp
        src/app/m3_write_ps_file.cpp
        src/app/m3_live_push.cpp)
target_link_libraries(n9_gb28181 PRIVATE n9_core)

if (APPLE)
    add_executable(n9_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n9_mac_tests PRIVATE n9_core)
endif ()
