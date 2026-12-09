cmake_minimum_required(VERSION 3.20)
project(n1_rtsp_server)

# C++20：和 N0 一样（指定初始化等）
set(CMAKE_CXX_STANDARD 20)

add_executable(n1_rtsp_server
        src/main.cpp
        src/app/app_config.h
        src/app/m1_signaling_only.h
        src/app/m1_signaling_only.cpp
        src/common/log.h
        src/common/socket_utils.h
        src/common/socket_utils.cpp
        src/common/base64.h
        src/common/base64.cpp
        src/common/file_utils.h
        src/common/file_utils.cpp
        src/media/video_codec.h
        src/media/annexb_nal_splitter.h
        src/media/annexb_nal_splitter.cpp
        src/media/parameter_sets.h
        src/media/parameter_sets.cpp
        src/rtsp/rtsp_request.h
        src/rtsp/rtsp_request.cpp
        src/rtsp/rtsp_response.h
        src/rtsp/rtsp_response.cpp
        src/rtsp/sdp_builder.h
        src/rtsp/sdp_builder.cpp
        src/rtsp/rtsp_session.h
        src/rtsp/rtsp_session.cpp
        src/pipeline/rtsp_server.h
        src/pipeline/rtsp_server.cpp)

# 头文件搜索目录加上 src：任何文件里都写 #include "common/log.h"
target_include_directories(n1_rtsp_server PRIVATE src)

# -Wall -Wextra：常用警告；-Wshadow：参数和成员同名时警告。Mac 上编测试版也打开
target_compile_options(n1_rtsp_server PRIVATE -Wall -Wextra -Wshadow)

find_package(Threads REQUIRED)
target_link_libraries(n1_rtsp_server PRIVATE Threads::Threads)
# M1 不用 MPP，所以不链接 rockchip_mpp；M3 加摄像头 + 编码时再加
