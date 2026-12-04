#pragma once
/**
 * 句柄的智能指针：MPP 句柄和 FILE* 的 std::unique_ptr 别名（MppPacketPtr、FilePtr……）和它们的删除器。
 *
 * 作用：C 风格的“句柄 + 释放函数”包成 unique_ptr 后，变量离开作用域时自动调用释放函数，
 * 不用再手写 goto 清理（这种写法在 C++ 里叫 RAII：构造时拿到资源，析构时释放）。
 *
 * 怎么读：std::unique_ptr<T, Deleter> 的第二个模板参数是“删除器”。
 * unique_ptr 析构时，如果里面存的指针不是 nullptr，就调用 Deleter()(指针)，
 * 也就是下面每个结构体里的 operator()。所以“释放资源”这件事只写一次，写在删除器里。
 *
 * MPP 的句柄（MppCtx、MppPacket、MppFrame……）在头文件里都是 typedef void*，
 * 所以 unique_ptr 的第一个模板参数写 void：unique_ptr<void, ...> 里存的就是 void*。
 *
 * 命名约定：这些类型的变量以 Ptr 结尾（packetPtr、frameGroupPtr），
 * 用的时候 .get() 取出裸句柄交给 MPP 的 C 函数。
 */

#include <cstdio>
#include <memory>
#include <rockchip/rk_mpi.h>

/// FILE* 的删除器：fclose 关闭文件（会先把缓冲区里没写完的数据写进文件）
struct FileCloser {
    void operator()(FILE *file) const { fclose(file); }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

/// MppCtx（一个 MPP 编解码器实例）的删除器：mpp_destroy 销毁实例，释放它内部的线程、硬件资源
struct MppCtxDestroyer {
    void operator()(MppCtx ctx) const { mpp_destroy(ctx); }
};
using MppCtxPtr = std::unique_ptr<void, MppCtxDestroyer>;

/// MppDecCfg（解码配置对象）的删除器：mpp_dec_cfg_deinit 释放配置对象本身（不影响已经设给解码器的配置）
struct MppDecCfgDeleter {
    void operator()(MppDecCfg cfg) const { mpp_dec_cfg_deinit(cfg); }
};
using MppDecCfgPtr = std::unique_ptr<void, MppDecCfgDeleter>;

/// MppPacket（一段码流的描述）的删除器：mpp_packet_deinit 要的是“句柄的地址”，所以取 &packet
struct MppPacketDeleter {
    void operator()(MppPacket packet) const { mpp_packet_deinit(&packet); }
};
using MppPacketPtr = std::unique_ptr<void, MppPacketDeleter>;

/// MppFrame（一帧图像的描述）的删除器：mpp_frame_deinit 释放帧，帧里的 MppBuffer 引用计数 -1，buffer 回到 BufferGroup
struct MppFrameDeleter {
    void operator()(MppFrame frame) const { mpp_frame_deinit(&frame); }
};
using MppFramePtr = std::unique_ptr<void, MppFrameDeleter>;

/// MppBufferGroup（一组 DMA buffer 组成的池）的删除器：mpp_buffer_group_put 释放整个池
struct MppBufferGroupDeleter {
    void operator()(MppBufferGroup group) const { mpp_buffer_group_put(group); }
};
using MppBufferGroupPtr = std::unique_ptr<void, MppBufferGroupDeleter>;
