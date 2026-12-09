//
// Created by DEV on 2026/11/26.
//

/*
 * MPP 相关的小工具：对齐宏、检查返回值的宏，以及几个 unique_ptr 删除器。
 *
 * 删除器是干什么的：std::unique_ptr 析构时默认调用 delete，但 FILE*、MppBuffer、MppFrame 这些
 * 不是 new 出来的，要用各自的释放函数（fclose、mpp_buffer_put、mpp_frame_deinit）。
 * 给 unique_ptr 指定一个"删除器"结构体，它析构时就改为调用删除器的 operator()。
 * 这样每条 return 路径都不用手写释放，漏不掉。
 */

// 防止同一个 .cpp 里被包含两次（decode_stage.h 直接包含一次，mpp_decoder.h 又包含一次），
// 否则 MppFrameDeleter 等结构体会被定义两遍，编译报"重复定义"
#pragma once

#include "common/log.h"
#include <cstdio> // FILE、fclose
#include <memory> // std::unique_ptr
#include <rockchip/rk_mpi.h>

// 把 x 向上对齐到 a 的整数倍（a 必须是 2 的幂）。例：ALIGN(1080, 16) = 1088
// 原理：先加 a-1 让它"进位"，再用 ~(a-1) 把低几位清零。a 不是 2 的幂时 ~(a-1) 不是这种形状，结果就错了
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))

// MPP_CHECK 打日志用的标签。inline 变量（C++17）：写在头文件里被多个 .cpp 包含，链接时也只有一份
inline const char* const kMppCheckTag = "MPP_CHECK";

/*
 * 调用一个返回 MPP_RET 的函数，不是 MPP_OK 就打印日志并 return failValue。
 * 用法：MPP_CHECK(mpp_init(ctx, MPP_CTX_DEC, codingType), false);
 * #expr：把参数原样变成字符串，日志里能看到是哪一行调用失败了。
 * do { ... } while (0)：让宏在 if 后面不加大括号时也能当成一条语句用
 */
#define MPP_CHECK(expr, failValue)                                                                       \
    do {                                                                                                 \
        MPP_RET mppRet = (expr);                                                                         \
        if (mppRet != MPP_OK) {                                                                          \
            LOGE(kMppCheckTag, "[FAIL] %s ret=%d (line %d)", #expr, static_cast<int>(mppRet), __LINE__); \
            return failValue;                                                                            \
        }                                                                                                \
    } while (0)


/** FilePtr 的删除器：析构时关闭文件 */
struct FileCloser {
    /**
     * @brief 关闭一个 fopen 打开的文件
     * @param[in] file  fopen 返回的 FILE*，不会是 nullptr（unique_ptr 里是空指针时不会调用删除器）
     * @return 无
     * @note fclose 会先把 C 库缓冲区里还没写出去的数据写到文件，再关闭。返回值（写失败）这里没有检查
     */
    void operator()(FILE* file) const {
        fclose(file);
    }
};
// 打开的文件，离开作用域时自动 fclose。例：FilePtr filePtr(fopen(path, "rb"));
using FilePtr = std::unique_ptr<FILE, FileCloser>;

/** MppBufferPtr 的删除器：析构时把 buffer 还回去 */
struct MppBufferDeleter {
    /**
     * @brief 释放一个 MppBuffer
     * @param[in] buffer  mpp_buffer_get 申请到的 buffer
     * @return 无
     * @note mpp_buffer_put 是"引用计数减 1"，不是立刻释放内存：计数到 0 时 buffer 回到它所属的 buffer 组。
     *       MppBuffer 本身是 void*，所以 unique_ptr 的第一个模板参数写 void
     */
    void operator()(MppBuffer buffer) const {
        mpp_buffer_put(buffer);
    }
};
// 自己申请的一块 MppBuffer，离开作用域时自动 mpp_buffer_put
using MppBufferPtr = std::unique_ptr<void, MppBufferDeleter>;

/** MppBufferGroupPtr 的删除器：析构时释放整个 buffer 组 */
struct MppBufferGroupDeleter {
    /**
     * @brief 释放一个 MppBufferGroup
     * @param[in] bufferGroup  mpp_buffer_group_get_internal 拿到的 buffer 组
     * @return 无
     * @note 用这个组的解码器要先销毁（mpp_destroy），组再释放：MppDecoder 里 bufferGroupPtr 是成员，
     *       析构函数体里先 mpp_destroy，函数体结束后成员才析构，顺序正好对
     */
    void operator()(MppBufferGroup bufferGroup) const {
        mpp_buffer_group_put(bufferGroup);
    }
};
// 一个 buffer 组（内存池），离开作用域时自动 mpp_buffer_group_put
using MppBufferGroupPtr = std::unique_ptr<void, MppBufferGroupDeleter>;

/** MppFramePtr 的删除器：析构时释放 MppFrame */
struct MppFrameDeleter {
    /**
     * @brief 释放一个 MppFrame
     * @param[in] frame  decode_get_frame 或 mpp_frame_init 得到的帧
     * @return 无
     * @note mpp_frame_deinit 要的是 MppFrame*（地址），所以写 &frame。
     *       解码器给的帧带着解码器内存池里的一块 buffer，deinit 时这块 buffer 回到池子，解码器才能拿它解后面的帧
     */
    void operator()(MppFrame frame) const {
        mpp_frame_deinit(&frame);
    }
};
// 一个 MppFrame，离开作用域时自动 mpp_frame_deinit
using MppFramePtr = std::unique_ptr<void, MppFrameDeleter>;

/** MppPacketPtr 的删除器：析构时释放 MppPacket */
struct MppPacketDeleter {
    /**
     * @brief 释放一个 MppPacket
     * @param[in] packet  mpp_packet_init 或 encode_get_packet 得到的包
     * @return 无
     * @note mpp_packet_deinit 要的也是地址，写 &packet。
     *       mpp_packet_init 包装的是我们自己的内存，deinit 只释放 MppPacket 这个"描述"，不释放那块内存
     */
    void operator()(MppPacket packet) const {
        mpp_packet_deinit(&packet);
    }
};
// 一个 MppPacket，离开作用域时自动 mpp_packet_deinit
using MppPacketPtr = std::unique_ptr<void, MppPacketDeleter>;
