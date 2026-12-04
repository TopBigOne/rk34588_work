cmake_minimum_required(VERSION 3.20)
project(n4_playback CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 板子：工具链文件把 PKG_CONFIG_LIBDIR 指到 sysroot（FFmpeg 4.4.1、sqlite3 3.39.2）。
# Mac：构建前 export PKG_CONFIG_PATH=/usr/local/ffmpeg/4.4/lib/pkgconfig:/opt/homebrew/opt/sqlite/lib/pkgconfig
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
pkg_check_modules(SQLITE REQUIRED IMPORTED_TARGET sqlite3)
find_package(Threads REQUIRED)

# 不依赖 MPP / RGA 的部分：Mac 上也能编、能测
add_library(n4_core STATIC
        src/index/record_index.cpp
        src/timeline/recording_timeline.cpp
        src/timeline/recording_timeline_selftest.cpp
        src/demux/mp4_demuxer.cpp
        src/video/annexb_converter.cpp
        src/playback/playback_clock.cpp
        src/playback/segment_reader.cpp)
target_include_directories(n4_core PUBLIC src)
target_link_libraries(n4_core PUBLIC PkgConfig::FFMPEG PkgConfig::SQLITE Threads::Threads)
target_compile_options(n4_core PUBLIC -Wall -Wextra -Wshadow)

if (APPLE)
    add_executable(n4_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n4_mac_tests PRIVATE n4_core)
else ()
    # AUTOMOC：带 Q_OBJECT 的头文件先过 moc。板子工具链里 moc 是 rk3588-toolchain.cmake 定义的 Qt5::moc（照 Day 8）
    set(CMAKE_AUTOMOC ON)
    find_package(Qt5 REQUIRED COMPONENTS Widgets)
    add_executable(n4_playback
            src/main.cpp
            src/app/m1_seek_to_time.cpp
            src/app/m2_play_across_segments.cpp
            src/app/m3_trick_play.cpp
            src/app/m4_playback_ui.cpp
            src/video/mpp_video_decoder.cpp
            src/video/rga_color_converter.cpp
            src/playback/decoded_frame_source.cpp
            src/playback/playback_engine.cpp
            src/ui/video_widget.cpp
            src/ui/timeline_bar.cpp
            src/ui/playback_controller.cpp
            src/ui/playback_window.cpp)
    target_link_libraries(n4_playback PRIVATE n4_core rockchip_mpp rga Qt5::Widgets)
    # 板子出厂的 MPP 太旧，运行时先找自己编的那份
    target_link_options(n4_playback PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
endif ()
