/**
 * Day 2：H.264 码流文件 → MPP 硬件解码 → NV12 文件
 *
 * 从 mpi_dec_test.c 裁剪出来的 mpi_dec_light.cpp + mpi_dec_utils.c 重构而来，按职责拆成：
 *   app/decode_config.h         这次解码的参数
 *   source/StreamFileReader     读码流文件，一次 4 KB
 *   decoder/MppDecoder          MPP 解码器：init / putPacket / getFrame（info change 在里面处理）
 *   sink/YuvFileWriter          把 NV12 帧去掉 stride 写进文件
 *   pipeline/DecodeLoop         读 → 送 → 取 → 写 的循环，决定什么时候停
 *   common/handle_ptrs.h        MPP 句柄和 FILE* 的 unique_ptr 别名（xxxPtr）
 *
 * 推荐阅读顺序：main.cpp → DecodeLoop::run → MppDecoder（init、putPacket、getFrame、handleInfoChange）
 *              → YuvFileWriter::writeFrame → StreamFileReader → handle_ptrs.h
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "app/decode_config.h"
#include "decoder/mpp_decoder.h"
#include "pipeline/decode_loop.h"
#include "sink/yuv_file_writer.h"
#include "source/stream_file_reader.h"

int main() {
    DecodeConfig config;

    // 第 1 步 准备三个部件。任何一步失败直接 return：已经创建的对象离开 main 时自动释放，不需要 goto
    StreamFileReader reader;
    if (!reader.open(config.inputFilePath)) {
        return EXIT_FAILURE;
    }

    YuvFileWriter yuvWriter;
    YuvFileWriter *yuvWriterOrNull = nullptr; // nullptr = 不保存 YUV
    if (!config.outputYuvPath.empty()) {
        if (!yuvWriter.open(config.outputYuvPath)) {
            return EXIT_FAILURE;
        }
        yuvWriterOrNull = &yuvWriter;
    }

    MppDecoder decoder;
    if (!decoder.init(config.codingType)) {
        return EXIT_FAILURE;
    }

    // 第 2 步 在单独的线程里跑解码循环。
    // std::thread 构造时就开始执行传进去的 lambda；[&decodeLoop] 表示 lambda 里用的是 main 里这个对象的引用
    DecodeLoop decodeLoop(reader, decoder, yuvWriterOrNull, config.targetFrameCount);
    auto startTime = std::chrono::steady_clock::now();
    std::thread decodeThread([&decodeLoop] { decodeLoop.run(); });

    // 第 3 步 无限循环模式：主线程等用户按 Enter，然后通知解码线程停下
    if (config.targetFrameCount < 0) {
        printf("**** 按 Enter 停止循环解码 ****\n");
        getchar();
        decodeLoop.requestStop();
    }

    // 第 4 步 等解码线程结束。join 之前 decodeLoop、decoder 等对象都不能销毁，线程还在用它们
    decodeThread.join();
    auto elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();
    printf("[main] 解码 %d 帧，用时 %lld ms\n", decodeLoop.getDecodedFrameCount(), static_cast<long long>(elapsedMs));

    // 第 5 步 return 后按创建的逆序析构：decodeLoop → decoder（reset + mpp_destroy，再释放帧 buffer 池）
    //        → yuvWriter（fclose）→ reader（fclose）
    return EXIT_SUCCESS;
}
