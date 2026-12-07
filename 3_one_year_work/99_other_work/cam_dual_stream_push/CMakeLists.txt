cmake_minimum_required(VERSION 3.20)
project(cam_dual_stream_push CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 全部依赖板子（V4L2、MPP、RGA），只交叉编译
if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    message(FATAL_ERROR "只能交叉编译：-DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake")
endif ()

# FFmpeg 6：Day 9 交叉编译的那份（sysroot 里自带的是 4.4）。头文件、库在 Mac 上的这个目录，板子上装在 /userdata/ffmpeg6/lib
set(FFMPEG6_DIR /Users/dev/rk-toolchain/ffmpeg6-rk3588)

add_executable(cam_dual_stream_push
        src/main.cpp
        src/app/app_config.h
        src/app/main_stream_to_file.h
        src/app/main_stream_to_file.cpp
        src/app/dual_stream_push.h
        src/app/dual_stream_push.cpp
        src/stream/rtsp_pusher.h
        src/stream/rtsp_pusher.cpp
        src/common/ffmpeg_utils.h
        src/common/nv12_picture.h
        src/common/nv12_picture.cpp
        src/rga/rga_resizer.h
        src/rga/rga_resizer.cpp
        src/common/log.h
        src/common/mpp_utils.h
        src/common/file_ptr.h
        src/common/stop_signal.h
        src/common/time_utils.h
        src/camera/camera_capture.h
        src/camera/camera_capture.cpp
        src/encoder/mpp_encoder.h
        src/encoder/mpp_encoder.cpp)
target_include_directories(cam_dual_stream_push PRIVATE src)
target_include_directories(cam_dual_stream_push SYSTEM PRIVATE ${FFMPEG6_DIR}/include)
target_link_libraries(cam_dual_stream_push PRIVATE
        rockchip_mpp
        rga
        ${FFMPEG6_DIR}/lib/libavformat.so
        ${FFMPEG6_DIR}/lib/libavcodec.so
        ${FFMPEG6_DIR}/lib/libavutil.so)
target_compile_options(cam_dual_stream_push PRIVATE -Wall -Wextra -Wshadow)
# -rpath：运行时先去这两个目录找库。板子 /usr/lib 里出厂的 MPP 太旧、FFmpeg 是 4.4，都要用自己编的那份
# -rpath-link：只在链接时用。libavcodec 还依赖 libswresample（程序没直接用），链接器要在这里找到它才能检查符号
target_link_options(cam_dual_stream_push PRIVATE
        "-Wl,-rpath,/userdata/mpp_build/lib:/userdata/ffmpeg6/lib"
        "-Wl,-rpath-link,${FFMPEG6_DIR}/lib")
