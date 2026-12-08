cmake_minimum_required(VERSION 4.3)
project(n0_nvr_mosaic)

set(CMAKE_CXX_STANDARD 20)

add_executable(n0_nvr_mosaic main.cpp
        common/log.h
        common/mpp_utils.h
        common/time_utils.h
        pipeline/decode_stage.cpp
        pipeline/decode_stage.h
        app/m1_decode_channels.cpp
        app/m1_decode_channels.h
        app/m2_compose_mosaic.h
        app/m2_compose_mosaic.cpp
        app/m3_encode_mosaic.cpp
        app/m3_encode_mosaic.h
        rga/rga_compositor.cpp
        rga/rga_compositor.h
        pipeline/mosaic_compose_stage.cpp
        pipeline/mosaic_compose_stage.h
        encoder/mpp_encoder.cpp
        encoder/mpp_encoder.h
        source/stream_file_reader.cpp
        source/stream_file_reader.h
        decoder/mpp_decoder.cpp
        decoder/mpp_decoder.h
        app/app_config.h
        common/nv12_picture.cpp
        common/nv12_picture.h
        pipeline/decode_channel.cpp
        pipeline/decode_channel.h
        pipeline/frame_queue.cpp
        pipeline/frame_queue.h
        sink/nv12_file_writer.cpp
        sink/nv12_file_writer.h
        sink/stream_file_writer.cpp
        sink/stream_file_writer.h
        pipeline/encode/encode_stage.h
        pipeline/encode/encode_stage.cpp
        sync/master_clock.cpp
        sync/master_clock.h
        app/channel_helpers.cpp
        app/channel_helpers.h
        app/m4_show_mosaic.cpp
        app/m4_show_mosaic.h
        app/m5_self_test.cpp
        app/m5_self_test.h
        app/m5_mosaic_by_clock.cpp
        app/m5_mosaic_by_clock.h
)

target_include_directories(n0_nvr_mosaic PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    # 链接 MPP 库：rockchip_mpp → 链接器参数 -lrockchip_mpp → 在 sysroot 里找 librockchip_mpp.so
    # V4L2 不用链接任何库：它是内核接口，open + ioctl 就行，头文件 linux/videodev2.h 在 sysroot 里
    # rga → -lrga → sysroot 里的 librga.so（M1 用 RGA 缩放）
    target_link_libraries(n0_nvr_mosaic PRIVATE rockchip_mpp rga)

    # 定义宏 RK_TARGET=1，可以在代码里用 #ifdef RK_TARGET 区分"板子上"和"Mac 上"
    target_compile_definitions(n0_nvr_mosaic PRIVATE RK_TARGET=1)
    target_compile_options(n0_nvr_mosaic PRIVATE -Wall -Wextra -Wshadow)

    # 板子 /usr/lib 里出厂的 MPP 库太旧，运行时优先加载自己编译的那份（/userdata/mpp_build/lib）
    # -Wl,-rpath,目录：把"运行时先去这个目录找库"写进程序文件，效果和 LD_LIBRARY_PATH 一样，
    # 在板子上直接 ./n0_nvr_mosaic 就能跑，CLion 用 GDB 调试也不用额外配置
    target_link_options(n0_nvr_mosaic PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
endif ()


