cmake_minimum_required(VERSION 3.20)
project(n5_mini_nvr CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 板子：工具链文件把 PKG_CONFIG_LIBDIR 指到 sysroot（FFmpeg 4.4.1、SQLite 3.39.2）
# Mac：先 export PKG_CONFIG_PATH=/usr/local/ffmpeg/4.4/lib/pkgconfig:/opt/homebrew/opt/sqlite/lib/pkgconfig
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
pkg_check_modules(SQLITE REQUIRED IMPORTED_TARGET sqlite3)
find_package(Threads REQUIRED)

# 不依赖 MPP / RGA / RKNN / Qt 的部分：板子程序和 Mac 共用
# 板子 glibc 2.37、工具链头文件 2.38：C++20 下 strtol / sscanf 会绑到 __isoc23_*@GLIBC_2.38，板子上启动就报错
# （2026-11-29 M4 加 N5_FAULT_LEAK_BYTES 时踩到）。强制包含兼容头，把它们绑回老版本
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    add_compile_options(-include /Users/dev/rk-toolchain/glibc237_compat.h)
endif ()

# M3 性能分析：perf 要符号和帧指针才能画出调用栈；-O2 让测出来的数接近正式编译（不开的话是 -O0，热点会失真）
option(N5_PROFILE "perf 用：-O2 -g -fno-omit-frame-pointer" OFF)
if (N5_PROFILE)
    add_compile_options(-O2 -g -fno-omit-frame-pointer)
endif ()

# M4 找泄漏：AddressSanitizer（含 LeakSanitizer，程序退出时打印没释放的内存和分配时的调用栈）。
# 板子上没有 libasan：用工具链里的 libasan.so.6，run_long_test.sh 推到 /userdata/n5/asan，rpath 指过去
option(N5_ASAN "AddressSanitizer：-fsanitize=address" OFF)
if (N5_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address "-Wl,-rpath,/userdata/n5/asan")
endif ()

add_library(n5_core STATIC
        src/config/nvr_config.cpp
        src/common/annexb_utils.cpp
        src/source/ffmpeg_frame_source.cpp
        src/storage/mp4_file_writer.cpp
        src/storage/mp4_probe.cpp
        src/storage/record_index.cpp
        src/storage/record_path_builder.cpp
        src/storage/segment_recorder.cpp
        src/storage/storage_reclaimer.cpp
        src/storage/index_repairer.cpp
        src/event/pre_record_buffer.cpp
        src/event/event_state_machine.cpp
        src/event/event_index.cpp
        src/event/event_recorder.cpp
        src/overlay/nv12_box_drawer.cpp
        src/npu/letterbox.cpp
        src/npu/nms.cpp
        src/npu/yolov5_post_process.cpp
        src/npu/yolov8_post_process.cpp
        src/app/probe_rtsp_channels.cpp
        src/pipeline/encoded_frame_queue.cpp)
target_include_directories(n5_core PUBLIC src)
target_link_libraries(n5_core PUBLIC PkgConfig::FFMPEG PkgConfig::SQLITE Threads::Threads)
target_compile_options(n5_core PUBLIC -Wall -Wextra -Wshadow)

if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # AUTOMOC：带 Q_OBJECT 的头文件先过 moc。板子工具链里 moc 是 rk3588-toolchain.cmake 定义的 Qt5::moc（照 N4）
    set(CMAKE_AUTOMOC ON)
    find_package(Qt5 REQUIRED COMPONENTS Widgets)
    add_executable(n5_mini_nvr
            src/main.cpp
            src/common/nv12_picture.cpp
            src/decoder/mpp_decoder.cpp
            src/rga/rga_compositor.cpp
            src/rga/rga_preprocessor.cpp
            src/video/rga_color_converter.cpp
            src/npu/rknn_model.cpp
            src/npu/object_detector.cpp
            src/overlay/nv12_frame_overlay.cpp
            src/sync/master_clock.cpp
            src/pipeline/frame_queue.cpp
            src/pipeline/detect_stage.cpp
            src/pipeline/mosaic_compose_stage.cpp
            src/pipeline/stream_decode_stage.cpp
            src/pipeline/nvr_channel.cpp
            src/app/nvr_app.cpp
            src/ui/video_widget.cpp
            src/ui/nvr_window.cpp)
    target_compile_definitions(n5_mini_nvr PRIVATE N5_BOARD_BUILD)
    # rknnrt → NPU；rockchip_mpp → 解码；rga → 拼图、颜色转换、检测前处理
    target_link_libraries(n5_mini_nvr PRIVATE n5_core rknnrt rockchip_mpp rga Qt5::Widgets)
    # /userdata/mpp_build/lib：新版 MPP；/userdata/n5/lib：板子上没有 librknnrt.so 时 push SDK 那份到这里
    target_link_options(n5_mini_nvr PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib:/userdata/n5/lib")
else ()
    # Mac：（先设 PKG_CONFIG_PATH，见上）cmake -B build-mac && cmake --build build-mac && ./build-mac/n5_mac_tests
    # n5_mini_nvr 在 Mac 上只有 probe 和 check-config（拉 SRS 的流、查配置），没有 run
    add_executable(n5_mini_nvr src/main.cpp)
    target_link_libraries(n5_mini_nvr PRIVATE n5_core)
    add_executable(n5_mac_tests src/tests/check.h src/tests/mac_tests.cpp)
    target_link_libraries(n5_mac_tests PRIVATE n5_core)
endif ()
