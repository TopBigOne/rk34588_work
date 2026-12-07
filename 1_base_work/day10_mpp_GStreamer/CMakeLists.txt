cmake_minimum_required(VERSION 3.20)
project(day10_mpp_GStreamer CXX)

# 学 GStreamer 应用编程：一个程序里放 4 个示例（都用到 Rockchip 的 mppvideodec / mpph264enc 插件）。
# 只支持交叉编译到板子：CMake options 填 -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    message(FATAL_ERROR "只支持交叉编译到 RK3588：CMake options 加 -DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake")
endif ()

# ---------------- GStreamer（sysroot 里自带 1.22.9 的头文件和库）----------------
# pkg_check_modules 读 sysroot/usr/lib/pkgconfig/ 下的 .pc 文件，生成 PkgConfig::XXX 目标，
# 链接它就自动带上头文件目录和 -l 参数：
#   gstreamer-1.0             核心库：pipeline、element、pad、bus、buffer        → -lgstreamer-1.0 -lgobject-2.0 -lglib-2.0
#   gstreamer-app-1.0         appsrc / appsink 的 C 接口（gst03、gst04 用）       → -lgstapp-1.0
#   gstreamer-video-1.0       GstVideoInfo、GstVideoFrame（gst03 用来读 stride） → -lgstvideo-1.0
#   gstreamer-allocators-1.0  gst_is_dmabuf_memory（gst02 用来判断是不是 dma-buf）→ -lgstallocators-1.0
# 注意：程序不链接 MPP，也不链接 mpp 插件。mppvideodec、mpph264enc 是运行时 GStreamer 从板子的插件目录里按名字加载的
find_package(PkgConfig REQUIRED)
pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GSTREAMER_APP REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
pkg_check_modules(GSTREAMER_VIDEO REQUIRED IMPORTED_TARGET gstreamer-video-1.0)
pkg_check_modules(GSTREAMER_ALLOCATORS REQUIRED IMPORTED_TARGET gstreamer-allocators-1.0)

# 一个可执行程序，src/main.cpp 按第一个参数（gst01～gst04、all）分发到 4 个示例
add_executable(day10_mpp_GStreamer
        src/main.cpp

        # 共用：GStreamer 对象的 unique_ptr 别名、切换 pipeline 状态、等 bus 消息
        src/common/gst_ptr.h
        src/common/gst_pipeline_control.h
        src/common/gst_pipeline_control.cpp

        # 4 个示例，每个一个文件，入口函数声明在 gst_examples.h
        src/examples/gst_examples.h
        src/examples/gst01_parse_launch_decode.cpp
        src/examples/gst02_build_pipeline_by_hand.cpp
        src/examples/gst03_appsink_save_nv12.cpp
        src/examples/gst04_appsrc_encode_h264.cpp)

# src：写 #include "common/gst_ptr.h" 这种带目录的路径
target_include_directories(day10_mpp_GStreamer PRIVATE src)

target_link_libraries(day10_mpp_GStreamer PRIVATE
        PkgConfig::GSTREAMER
        PkgConfig::GSTREAMER_APP
        PkgConfig::GSTREAMER_VIDEO
        PkgConfig::GSTREAMER_ALLOCATORS)

# -Wall -Wextra：打开常用警告；-Wshadow：内层名字遮住外层同名变量时警告（项目规范要求）
target_compile_options(day10_mpp_GStreamer PRIVATE -Wall -Wextra -Wshadow)
