cmake_minimum_required(VERSION 3.20)
project(day6_malloc_mpp_buffer_type)

set(CMAKE_CXX_STANDARD 17)

# AUTOMOC：CMake 自动找出带 Q_OBJECT 的头文件，先用 moc 生成信号槽需要的 moc_xxx.cpp，再一起编译。
# 用板子工具链编译时，moc 是 rk3588-toolchain.cmake 里定义的 Qt5::moc（转发到 rk-dev 里执行）
set(CMAKE_AUTOMOC ON)

add_executable(day6_malloc_mpp_buffer_type
        src/main.cpp
        src/common/log.h
        src/common/mpp_utils.h
        src/common/ffmpeg_utils.h
        src/common/time_utils.h
        src/demux/mp4_demuxer.h
        src/demux/mp4_demuxer.cpp
        src/video/decode/annexb_converter.h
        src/video/decode/annexb_converter.cpp
        src/video/frame_buffer_mode/frame_buffer_mode.h
        src/video/frame_buffer_mode/frame_buffer_mode.cpp
        src/video/frame_buffer_mode/internal/pure_internal_frame_buffer_mode.h
        src/video/frame_buffer_mode/internal/pure_internal_frame_buffer_mode.cpp
        src/video/frame_buffer_mode/internal/half_internal_frame_buffer_mode.h
        src/video/frame_buffer_mode/internal/half_internal_frame_buffer_mode.cpp
        src/video/frame_buffer_mode/external/external_frame_buffer_mode.h
        src/video/frame_buffer_mode/external/external_frame_buffer_mode.cpp
        src/video/frame_buffer_mode/external/external_dma_heap_frame_buffer_mode.h
        src/video/frame_buffer_mode/external/external_dma_heap_frame_buffer_mode.cpp
        src/video/frame_buffer_mode/external/external_drm_dumb_frame_buffer_mode.h
        src/video/frame_buffer_mode/external/external_drm_dumb_frame_buffer_mode.cpp
        src/video/decode/mpp_video_decoder.h
        src/video/decode/mpp_video_decoder.cpp
        src/video/convert/rgbx_picture.h
        src/video/convert/rga_color_converter.h
        src/video/convert/rga_color_converter.cpp
        src/audio/software_audio_decoder.h
        src/audio/software_audio_decoder.cpp
        src/audio/audio_resampler.h
        src/audio/audio_resampler.cpp
        src/audio/audio_output_format.h
        src/audio/alsa_audio_output.h
        src/audio/alsa_audio_output.cpp
        src/sync/media_clock.h
        src/sync/media_clock.cpp
        src/pipeline/playback_state.h
        src/pipeline/packet_queue.h
        src/pipeline/packet_queue.cpp
        src/pipeline/demux_worker.h
        src/pipeline/demux_worker.cpp
        src/pipeline/video_worker.h
        src/pipeline/video_worker.cpp
        src/pipeline/audio_worker.h
        src/pipeline/audio_worker.cpp
        src/player/player_controller.h
        src/player/player_controller.cpp
        src/player/desktop_volume_watcher.h
        src/player/desktop_volume_watcher.cpp
        src/ui/touch_seek_slider.h
        src/ui/touch_seek_slider.cpp
        src/ui/video_widget.h
        src/ui/video_widget.cpp
        src/ui/buffer_mode_dialog.h
        src/ui/buffer_mode_dialog.cpp
        src/ui/video_file_dialog.h
        src/ui/video_file_dialog.cpp
        src/ui/systemui_client.h
        src/ui/systemui_client.cpp
        src/ui/player_window.h
        src/ui/player_window.cpp
        src/app/m1_decode_video_to_nv12.h
        src/app/m1_decode_video_to_nv12.cpp
        src/app/m3_play_audio_only.h
        src/app/m3_play_audio_only.cpp)

# 头文件搜索目录加上 src：任何文件里都写 #include "common/log.h"，不用数 ../ 有几层
target_include_directories(day6_malloc_mpp_buffer_type PRIVATE src)

# -Wall -Wextra：打开常用警告；-Wshadow：参数和成员同名时警告（项目代码规范要求）
target_compile_options(day6_malloc_mpp_buffer_type PRIVATE -Wall -Wextra -Wshadow)

# Qt5：在 sysroot 里找 usr/lib/cmake/Qt5Widgets/Qt5WidgetsConfig.cmake，Widgets 会顺带找到 Core、Gui。
# RemoteObjects：从桌面图标（BufferTest）启动时和正点原子桌面 systemui 通信（ui/systemui_client.h）。
# sysroot 里 Qt5RemoteObjectsConfigExtras.cmake 把代码生成工具 repc 的路径写死成 /opt/atk-dlrk3588-toolchain/bin/repc，
# Mac 上没有这个文件，find_package 会报"文件不存在"。它写的是 if (NOT TARGET Qt5::repc) 才去检查，
# 我们用"动态副本"不需要 repc，所以先建一个空的 Qt5::repc 占位，让它跳过检查（和 day8 一样）。
# 另外 Qt5RemoteObjectsMacros.cmake 还要求变量 Qt5RemoteObjects_REPC_EXECUTABLE 不为空，也给它一个占位值
# （只有调用 qt5_generate_repc 时才会真的去执行它，我们不调用）
if (NOT TARGET Qt5::repc)
    add_executable(Qt5::repc IMPORTED)
    set_target_properties(Qt5::repc PROPERTIES IMPORTED_LOCATION /repc_not_used)
endif ()
set(Qt5RemoteObjects_REPC_EXECUTABLE /repc_not_used)
find_package(Qt5 REQUIRED COMPONENTS Widgets RemoteObjects)

# ffmpeg 和 ALSA 没有 CMake 配置文件，只有 pkg-config 的 .pc 文件（sysroot/usr/lib/pkgconfig/libavformat.pc 等）。
# pkg_check_modules(变量前缀 REQUIRED IMPORTED_TARGET 模块...)：读这些 .pc，生成一个导入的 target
# PkgConfig::变量前缀，链接它就同时得到头文件目录和 -lavformat -lavcodec ... 这些链接参数。
# 工具链文件里已经把 PKG_CONFIG_LIBDIR 指到 sysroot，所以找到的是板子的库，不是 Mac 的
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)

# Threads::Threads → 多线程要的库（std::thread）
find_package(Threads REQUIRED)

# rockchip_mpp → -lrockchip_mpp（视频硬解）；rga → -lrga（颜色转换 + 缩放）
target_link_libraries(day6_malloc_mpp_buffer_type PRIVATE
        Qt5::Widgets
        Qt5::RemoteObjects
        PkgConfig::FFMPEG
        PkgConfig::ALSA
        rockchip_mpp
        rga
        Threads::Threads)

# 板子 /usr/lib 里出厂的 MPP 库太旧，运行时优先加载自己编译的那份（/userdata/mpp_build/lib）
# -Wl,-rpath,目录：把"运行时先去这个目录找库"写进程序文件，效果和 LD_LIBRARY_PATH 一样
target_link_options(day6_malloc_mpp_buffer_type PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
