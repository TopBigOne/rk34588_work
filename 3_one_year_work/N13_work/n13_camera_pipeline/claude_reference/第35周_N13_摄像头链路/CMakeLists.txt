cmake_minimum_required(VERSION 3.20)
project(n13_camera_pipeline CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 全部依赖板子（V4L2、I2C、MPP），只交叉编译
if (NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    message(FATAL_ERROR "只能交叉编译：-DCMAKE_TOOLCHAIN_FILE=/Users/dev/rk-toolchain/rk3588-toolchain.cmake")
endif ()

add_executable(n13_camera_pipeline
        src/main.cpp
        src/common/log.h
        src/common/mpp_utils.h
        src/common/file_ptr.h
        src/common/time_utils.h
        src/common/stop_signal.h
        src/camera/camera_capture.h
        src/camera/camera_capture.cpp
        src/encoder/mpp_encoder.h
        src/encoder/mpp_encoder.cpp
        src/sensor/sensor_register_reader.h
        src/sensor/sensor_register_reader.cpp
        src/app/app_config.h
        src/app/m2_read_sensor.h
        src/app/m2_read_sensor.cpp
        src/app/m2_capture_encode.h
        src/app/m2_capture_encode.cpp)
target_include_directories(n13_camera_pipeline PRIVATE src)
target_link_libraries(n13_camera_pipeline PRIVATE rockchip_mpp)
target_compile_options(n13_camera_pipeline PRIVATE -Wall -Wextra -Wshadow)
# 板子 /usr/lib 里出厂的 MPP 太旧，运行时先找自己编的那份
target_link_options(n13_camera_pipeline PRIVATE "-Wl,-rpath,/userdata/mpp_build/lib")
