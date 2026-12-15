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
)


# 头文件搜索目录加上 src：任何文件里都写 #include "common/log.h"
target_include_directories(rtsp_server_m1 PRIVATE src)

# -Wall -Wextra：常用警告；-Wshadow：参数和成员同名时警告。Mac 上编测试版也打开
target_compile_options(rtsp_server_m1 PRIVATE -Wall -Wextra -Wshadow)

find_package(Threads REQUIRED)
target_link_libraries(rtsp_server_m1 PRIVATE Threads::Threads)
# M1 不用 MPP，所以不链接 rockchip_mpp；M3 加摄像头 + 编码时再加

