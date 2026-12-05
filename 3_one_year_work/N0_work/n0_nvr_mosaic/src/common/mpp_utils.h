//
// Created by DEV on 2026/11/26.
//

// 防止同一个 .cpp 里被包含两次（decode_stage.h 直接包含一次，mpp_decoder.h 又包含一次），
// 否则 MppFrameDeleter 等结构体会被定义两遍，MppFramePtr 就有了两个“同名不同类型”的定义
#pragma once

#include "common/log.h"
#include <cstdio>
#include <memory>
#include <rockchip/rk_mpi.h>

// 把 x 向上对齐到 a 的整数倍（a 必须是 2 的幂）。例：ALIGN(1080, 16) = 1088
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))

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


struct FileCloser {
    void operator()(FILE* file) const {
        fclose(file);
    }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

struct MppBufferDeleter {
    void operator()(MppBuffer buffer) const {
        mpp_buffer_put(buffer);
    }
};
using MppBufferPtr = std::unique_ptr<void, MppBufferDeleter>;

struct MppBufferGroupDeleter {
    void operator()(MppBufferGroup bufferGroup) const {
        mpp_buffer_group_put(bufferGroup);
    }
};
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
using MppFramePtr = std::unique_ptr<void, MppFrameDeleter>;

/** MppPacketPtr 的删除器：析构时释放 MppPacket */
struct MppPacketDeleter {
    /**
     * @brief 释放一个 MppPacket
     * @param[in] packet  mpp_packet_init 或 encode_get_packet 得到的包
     * @return 无
     * @note mpp_packet_deinit 要的也是地址，写 &packet
     */
    void operator()(MppPacket packet) const {
        mpp_packet_deinit(&packet);
    }
};
using MppPacketPtr = std::unique_ptr<void, MppPacketDeleter>;
