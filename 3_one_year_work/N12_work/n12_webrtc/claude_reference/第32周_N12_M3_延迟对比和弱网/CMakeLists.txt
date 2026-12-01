cmake_minimum_required(VERSION 3.20)
project(n12_webrtc CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# libdatachannel：板子用 tools/build_libdatachannel_for_board.sh 交叉编译的那份；
# Mac 上（只跑测试）用 Mac 本机编的那份（见 doc/交叉编译libdatachannel和libwebrtc.md 第 1 节）
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(LIBDATACHANNEL_ROOT /Users/dev/rk-toolchain/libdatachannel-rk3588 CACHE PATH "")
    set(LIBDATACHANNEL_LIBRARY ${LIBDATACHANNEL_ROOT}/lib/libdatachannel.so)
    # 运行时先找自己编的 MPP、自己编的 libdatachannel
    set(BOARD_RPATH "-Wl,-rpath,/userdata/mpp_build/lib:/userdata/libdatachannel/lib")
else ()
    set(LIBDATACHANNEL_ROOT /Users/dev/Documents/AV/third_lib/libdatachannel/install-mac CACHE PATH "")
    set(LIBDATACHANNEL_LIBRARY ${LIBDATACHANNEL_ROOT}/lib/libdatachannel.dylib)
    set(BOARD_RPATH "")  # Mac：CMake 链接完整路径的 .dylib 时会自动加 rpath
endif ()
find_package(Threads REQUIRED)

# 不依赖 libdatachannel 的部分单独成库，Mac 单测也用
add_library(n12_core STATIC
        src/common/video_codec.h
        src/common/file_ptr.h
        src/source/access_unit_source.h
        src/source/h264_nal_utils.h
        src/source/h264_nal_utils.cpp
        src/source/h264_sps_parser.h
        src/source/h264_sps_parser.cpp
        src/source/file_access_unit_source.h
        src/source/file_access_unit_source.cpp
        src/webrtc/sdp_text.h
        src/webrtc/sdp_text.cpp
        src/webrtc/rtcp_feedback_parser.h
        src/webrtc/rtcp_feedback_parser.cpp
        src/pipeline/timed_access_unit.h
        src/pipeline/access_unit_queue.h
        src/pipeline/access_unit_queue.cpp)
target_include_directories(n12_core PUBLIC src)

add_library(n12_webrtc_lib STATIC
        src/webrtc/peer_session.h
        src/webrtc/peer_session.cpp
        src/webrtc/stdin_signaling.h
        src/webrtc/stdin_signaling.cpp
        src/webrtc/websocket_signaling.h
        src/webrtc/websocket_signaling.cpp
        src/webrtc/rtc_defaults.h
        src/webrtc/h264_track_sender.h
        src/webrtc/h264_track_sender.cpp
        src/webrtc/webrtc_live_service.h
        src/webrtc/webrtc_live_service.cpp
        src/webrtc/rtp_packet_dropper.h
        src/webrtc/rtp_packet_dropper.cpp)
target_include_directories(n12_webrtc_lib PUBLIC src)
# SYSTEM：库自己头文件里的 -Wshadow 警告不算我们的
target_include_directories(n12_webrtc_lib SYSTEM PUBLIC ${LIBDATACHANNEL_ROOT}/include)
target_link_libraries(n12_webrtc_lib PUBLIC n12_core ${LIBDATACHANNEL_LIBRARY} Threads::Threads)

add_executable(n12_webrtc
        src/main.cpp
        src/common/log.h
        src/common/time_utils.h
        src/common/stop_signal.h
        src/app/app_config.h
        src/app/m0_libdatachannel_smoke.h
        src/app/m0_libdatachannel_smoke.cpp
        src/app/m1_connect_only.h
        src/app/m1_connect_only.cpp
        src/app/video_source_factory.h
        src/app/video_source_factory.cpp
        src/app/m2_send_video.h
        src/app/m2_send_video.cpp
        src/sink/ffmpeg_rtmp_publisher.h
        src/sink/ffmpeg_rtmp_publisher.cpp
        src/pipeline/rtmp_push_worker.h
        src/pipeline/rtmp_push_worker.cpp
        src/app/m3_three_protocol_latency.h
        src/app/m3_three_protocol_latency.cpp)
target_link_libraries(n12_webrtc PRIVATE n12_webrtc_lib)
# FFmpeg（M3 推 RTMP）：板子用 sysroot 里的 4.4.1（工具链文件让 pkg-config 只查 sysroot），Mac 用 /usr/local/ffmpeg/4.4
if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(ENV{PKG_CONFIG_PATH} /usr/local/ffmpeg/4.4/lib/pkgconfig)
endif ()
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
target_link_libraries(n12_webrtc PRIVATE PkgConfig::FFMPEG)
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # 摄像头 + MPP 编码只在板子上编
    target_sources(n12_webrtc PRIVATE
            src/common/mpp_utils.h
            src/camera/camera_capture.h
            src/camera/camera_capture.cpp
            src/encoder/mpp_encoder.h
            src/encoder/mpp_encoder.cpp
            src/source/camera_access_unit_source.h
            src/source/camera_access_unit_source.cpp)
    target_compile_definitions(n12_webrtc PRIVATE RK_TARGET=1)
    target_link_libraries(n12_webrtc PRIVATE rockchip_mpp)
endif ()
target_link_options(n12_webrtc PRIVATE ${BOARD_RPATH})

# 测试用接收端（代替浏览器），Mac 和板子都能编
add_executable(n12_test_receiver test_receiver/n12_test_receiver.cpp)
target_link_libraries(n12_test_receiver PRIVATE n12_webrtc_lib)
target_link_options(n12_test_receiver PRIVATE ${BOARD_RPATH})

if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    add_executable(n12_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n12_mac_tests PRIVATE n12_core)
endif ()

foreach (targetName n12_core n12_webrtc_lib n12_webrtc n12_test_receiver)
    target_compile_options(${targetName} PRIVATE -Wall -Wextra -Wshadow)
endforeach ()
