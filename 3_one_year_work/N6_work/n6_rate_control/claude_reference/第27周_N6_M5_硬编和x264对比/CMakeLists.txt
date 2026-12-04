cmake_minimum_required(VERSION 3.20)
project(n6_rate_control CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 板子：工具链文件把 PKG_CONFIG_LIBDIR 指到 sysroot（FFmpeg 4.4.1，编译配置带 --enable-libx264）。
#       不要链 Day 9 的 FFmpeg 6（~/rk-toolchain/ffmpeg6-rk3588，没有 libx264），rpath 里也不能有 /userdata/ffmpeg6/lib
# Mac：构建前 export PKG_CONFIG_PATH=/usr/local/ffmpeg/4.4/lib/pkgconfig（Mac 的 FFmpeg 没有 libx264，测试用 h264_videotoolbox）
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavutil)

# 不依赖 MPP / V4L2 的部分：Mac 上也能编、能测
add_library(n6_core STATIC
        src/app/experiment_args.cpp
        src/app/run_x264_encode.cpp
        src/common/process_cpu_meter.cpp
        src/encoder/x264_encoder.cpp
        src/source/yuv_file_reader.cpp
        src/sink/frame_stats_writer.cpp
        src/sink/run_summary_writer.cpp
        src/sink/stream_file_writer.cpp)
target_include_directories(n6_core PUBLIC src)
target_link_libraries(n6_core PUBLIC PkgConfig::FFMPEG)
target_compile_options(n6_core PUBLIC -Wall -Wextra -Wshadow)

if (APPLE)
    add_executable(n6_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n6_mac_tests PRIVATE n6_core)
else ()
    add_executable(n6_rate_control
            src/main.cpp
            src/app/run_capture.cpp
            src/app/run_mpp_encode.cpp
            src/source/camera_raw_capture.cpp
            src/encoder/mpp_encoder.cpp
            src/encoder/mpp_smart_gop_ref.cpp)
    target_link_libraries(n6_rate_control PRIVATE n6_core rockchip_mpp)
    # 板子出厂的 MPP 太旧，运行时先找自己编的那份；libavcodec 用板子 /usr/lib 里出厂的（和 sysroot 同一套 Buildroot）
    target_link_options(n6_rate_control PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
endif ()
