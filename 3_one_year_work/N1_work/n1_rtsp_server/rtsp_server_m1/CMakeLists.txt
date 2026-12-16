cmake_minimum_required(VERSION 4.2.1)
project(rtsp_server_m1)

set(CMAKE_CXX_STANDARD 20)

add_executable(rtsp_server_m1
        src/main.cpp
        src/app/m1_signaling_only.h
        src/app/m1_signaling_only.cpp
        src/app/app_config.h
        src/common/base64.h
        src/common/base64.cpp
        src/common/file_utils.cpp
        src/common/file_utils.h
        src/common/socket_utils.cpp
        src/common/socket_utils.h
        src/media/video_codec.h
        src/media/annexb_nal_splitter.cpp
        src/media/annexb_nal_splitter.h
        src/media/parameter_sets.cpp
        src/media/parameter_sets.h
        src/pipeline/rtsp_server.h
        src/pipeline/rtsp_server.cpp
        src/rtsp/rtsp_request.cpp
        src/rtsp/rtsp_request.h
        src/rtsp/rtsp_response.cpp
        src/rtsp/rtsp_response.h
        src/rtsp/rtsp_session.h
        src/rtsp/rtsp_session.cpp
        src/rtsp/sdp_builder.cpp
        src/rtsp/sdp_builder.h
        # ---- M2 新增 ----
        src/app/m2_h264_file_stream.cpp
        src/app/m2_h264_file_stream.h
        src/common/frame_pacer.cpp
        src/common/frame_pacer.h
        src/common/time_utils.h
        src/media/access_unit.cpp
        src/media/access_unit.h
        src/media/nal_unit.cpp
        src/media/nal_unit.h
        src/pipeline/stream_sender.cpp
        src/pipeline/stream_sender.h
        src/rtp/interleaved_frame.cpp
        src/rtp/interleaved_frame.h
        src/rtp/rtp_header.cpp
        src/rtp/rtp_header.h
        src/rtp/rtp_packetizer.cpp
        src/rtp/rtp_packetizer.h
        # ---- M3 新增（Mac、板子都编）----
        src/app/m3_single_client_stream.cpp
        src/app/m3_single_client_stream.h
        src/source/access_unit_source.h
        src/source/file_access_unit_source.cpp
        src/source/file_access_unit_source.h
)


# 头文件搜索目录加上 src：任何文件里都写 #include "common/log.h"
target_include_directories(rtsp_server_m1 PRIVATE src)

# -Wall -Wextra：常用警告；-Wshadow：参数和成员同名时警告。Mac 上编测试版也打开
target_compile_options(rtsp_server_m1 PRIVATE -Wall -Wextra -Wshadow)

find_package(Threads REQUIRED)
target_link_libraries(rtsp_server_m1 PRIVATE Threads::Threads)
# Threads：M2 起 PLAY 后有发送线程（std::thread）

# ---- M3 新增（只在板子上编）----
# CMAKE_SYSTEM_PROCESSOR：目标机的 CPU。交叉编译时工具链文件把它设成 aarch64；Mac 上编测试版时是 arm64 / x86_64
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # 摄像头（V4L2）+ MPP 编码。Mac 上没有这些头文件和库，所以 Mac 版的 m3 camera 只打印“不支持”
    target_sources(rtsp_server_m1 PRIVATE
            src/camera/camera_capture.cpp
            src/camera/camera_capture.h
            src/encoder/mpp_encoder.cpp
            src/encoder/mpp_encoder.h
            src/common/mpp_utils.h
            src/source/camera_access_unit_source.cpp
            src/source/camera_access_unit_source.h
    )
    # 相当于每个 .cpp 开头都有 #define N1_HAS_CAMERA，代码里用 #ifdef N1_HAS_CAMERA 包住摄像头部分
    target_compile_definitions(rtsp_server_m1 PRIVATE N1_HAS_CAMERA)
    # rockchip_mpp → 链接参数 -lrockchip_mpp → 在 sysroot 里找 librockchip_mpp.so
    target_link_libraries(rtsp_server_m1 PRIVATE rockchip_mpp)
    # 板子 /usr/lib 里出厂的 MPP 库太旧，rpath 让程序运行时优先到 /userdata/mpp_build/lib 找库
    target_link_options(rtsp_server_m1 PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
endif ()

