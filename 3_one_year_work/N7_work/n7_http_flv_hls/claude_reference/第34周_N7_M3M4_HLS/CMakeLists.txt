cmake_minimum_required(VERSION 3.20)
project(n7_http_flv_hls CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

# 不依赖 MPP（码流来源是文件），板子和 Mac 编的是同一份代码
add_library(n7_core STATIC
        src/source/h264_nal_utils.cpp
        src/source/file_access_unit_source.cpp
        src/pipeline/access_unit_queue.cpp
        src/mux/avc_decoder_config.cpp
        src/mux/flv_tag_builder.cpp
        src/mux/crc32_mpeg2.cpp
        src/mux/ts_muxer.cpp
        src/net/tcp_socket.cpp
        src/net/http_server.cpp
        src/sink/flv_file_writer.cpp
        src/sink/http_flv_hub.cpp
        src/sink/http_flv_session.cpp
        src/sink/hls_segmenter.cpp
        src/app/live_source_loop.cpp
        src/app/http_routes.cpp
        src/app/m1_write_flv_file.cpp
        src/app/m2_http_flv_live.cpp
        src/app/m3_http_flv_and_hls.cpp)
target_include_directories(n7_core PUBLIC src)
target_link_libraries(n7_core PUBLIC Threads::Threads)
target_compile_options(n7_core PUBLIC -Wall -Wextra -Wshadow)

add_executable(n7_http_flv_hls src/main.cpp)
target_link_libraries(n7_http_flv_hls PRIVATE n7_core)

if (APPLE)
    add_executable(n7_mac_tests tests/mac_tests.cpp)
    target_link_libraries(n7_mac_tests PRIVATE n7_core)
endif ()
