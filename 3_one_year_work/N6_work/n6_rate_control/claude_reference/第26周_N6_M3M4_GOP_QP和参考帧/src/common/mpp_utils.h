// 复制自 3_one_year_work/N0_work/n0_nvr_mosaic/claude_reference/第02周_N0_M4和M5上板/src/common/mpp_utils.h
// 改动：FilePtr 挪到 common/file_ptr.h；删除器上的 Doxygen 注释先去掉（参考代码只要代码）
#pragma once

#include <memory>
#include <rockchip/rk_mpi.h>

#include "common/file_ptr.h"
#include "common/log.h"

#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))

inline const char *const kMppCheckTag = "MPP_CHECK";

#define MPP_CHECK(expr, failValue)                                                                                     \
    do {                                                                                                               \
        MPP_RET mppRet = (expr);                                                                                       \
        if (mppRet != MPP_OK) {                                                                                        \
            LOGE(kMppCheckTag, "[FAIL] %s ret=%d (line %d)", #expr, static_cast<int>(mppRet), __LINE__);               \
            return failValue;                                                                                          \
        }                                                                                                              \
    } while (0)

// 析构顺序：先 MppBufferPtr（buffer 还回组里），再 MppBufferGroupPtr
struct MppBufferGroupDeleter {
    void operator()(MppBufferGroup bufferGroup) const { mpp_buffer_group_put(bufferGroup); }
};
using MppBufferGroupPtr = std::unique_ptr<void, MppBufferGroupDeleter>;

struct MppBufferDeleter {
    void operator()(MppBuffer buffer) const { mpp_buffer_put(buffer); }
};
using MppBufferPtr = std::unique_ptr<void, MppBufferDeleter>;

struct MppFrameDeleter {
    void operator()(MppFrame frame) const { mpp_frame_deinit(&frame); }
};
using MppFramePtr = std::unique_ptr<void, MppFrameDeleter>;

struct MppPacketDeleter {
    void operator()(MppPacket packet) const { mpp_packet_deinit(&packet); }
};
using MppPacketPtr = std::unique_ptr<void, MppPacketDeleter>;

// smart GOP 的参考帧配置：mpp_enc_ref_cfg_init 得到，MPP_ENC_SET_CFG 之后就可以释放（mpi_enc_test.c 第 508 行）
struct MppEncRefCfgDeleter {
    void operator()(MppEncRefCfg refCfg) const { mpp_enc_ref_cfg_deinit(&refCfg); }
};
using MppEncRefCfgPtr = std::unique_ptr<void, MppEncRefCfgDeleter>;
