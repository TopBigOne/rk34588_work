cmake_minimum_required(VERSION 3.20)
project(n1_rtsp_server)

# C++20：和 N0 一样（指定初始化等）
set(CMAKE_CXX_STANDARD 20)

add_executable(n1_rtsp_server
        src/main.cpp
        src/app/app_config.h
        src/app/command_line.cpp
        src/app/command_line.h
        src/app/m1_signaling_only.cpp
        src/app/m1_signaling_only.h
        src/app/m2_h264_file_stream.cpp
        src/app/m2_h264_file_stream.h
        src/app/m3_single_client_stream.cpp
        src/app/m3_single_client_stream.h
        src/app/m4_multi_client_stream.cpp
        src/app/m4_multi_client_stream.h
        src/common/base64.cpp
        src/common/base64.h
        src/common/fault_injection_config.h
        src/common/file_utils.cpp
        src/common/file_utils.h
        src/common/frame_pacer.cpp
        src/common/frame_pacer.h
        src/common/log.h
        src/common/socket_utils.cpp
        src/common/socket_utils.h
        src/common/time_utils.h
        src/media/access_unit.cpp
        src/media/access_unit.h
        src/media/annexb_nal_splitter.cpp
        src/media/annexb_nal_splitter.h
        src/media/nal_unit.cpp
        src/media/nal_unit.h
        src/media/parameter_sets.cpp
        src/media/parameter_sets.h
        src/media/video_codec.h
        src/pipeline/client_frame_queue.cpp
        src/pipeline/client_frame_queue.h
        src/pipeline/hub_subscriber_source.cpp
        src/pipeline/hub_subscriber_source.h
        src/pipeline/rtsp_server.cpp
        src/pipeline/rtsp_server.h
        src/pipeline/stream_hub.cpp
        src/pipeline/stream_hub.h
        src/pipeline/stream_sender.cpp
        src/pipeline/stream_sender.h
        src/rtp/interleaved_frame.cpp
        src/rtp/interleaved_frame.h
        src/rtp/rtp_header.cpp
        src/rtp/rtp_header.h
        src/rtp/rtp_packetizer.cpp
        src/rtp/rtp_packetizer.h
        src/rtsp/rtsp_request.cpp
        src/rtsp/rtsp_request.h
        src/rtsp/rtsp_response.cpp
        src/rtsp/rtsp_response.h
        src/rtsp/rtsp_session.cpp
        src/rtsp/rtsp_session.h
        src/rtsp/sdp_builder.cpp
        src/rtsp/sdp_builder.h
        src/source/access_unit_source.h
        src/source/file_access_unit_source.cpp
        src/source/file_access_unit_source.h)

# 头文件搜索目录加上 src：任何文件里都写 #include "common/log.h"
target_include_directories(n1_rtsp_server PRIVATE src)

# -Wall -Wextra：常用警告；-Wshadow：参数和成员同名时警告。Mac 上编测试版也打开
target_compile_options(n1_rtsp_server PRIVATE -Wall -Wextra -Wshadow)

find_package(Threads REQUIRED)
target_link_libraries(n1_rtsp_server PRIVATE Threads::Threads)

if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # 板子：摄像头（V4L2）+ MPP 编码。Mac 上编测试版时没有这些头文件和库，m3 camera 会提示不支持
    target_sources(n1_rtsp_server PRIVATE
            src/camera/camera_capture.cpp
            src/camera/camera_capture.h
            src/encoder/mpp_encoder.cpp
            src/encoder/mpp_encoder.h
            src/common/mpp_utils.h
            src/source/camera_access_unit_source.cpp
            src/source/camera_access_unit_source.h
    )
    target_compile_definitions(n1_rtsp_server PRIVATE N1_HAS_CAMERA)
    # rockchip_mpp → -lrockchip_mpp → sysroot 里的 librockchip_mpp.so
    target_link_libraries(n1_rtsp_server PRIVATE rockchip_mpp)
    # 板子 /usr/lib 里出厂的 MPP 库太旧，运行时优先加载 /userdata/mpp_build/lib 里的
    target_link_options(n1_rtsp_server PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
endif ()
