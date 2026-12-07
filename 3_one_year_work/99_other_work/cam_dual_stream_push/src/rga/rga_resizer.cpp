// 来源：1_base_work/day4_rga/src/rga/rga_resizer.cpp（逻辑不变；函数改驼峰，include 改成从 src 算起的路径，补注释）
#include "rga/rga_resizer.h"

// im2d.hpp 里 imcheck 的默认参数用到了 memset，但它自己没 include <cstring>：必须在它前面 include，否则编译报 memset 未声明
#include <cstring>
#include <rga/im2d.h>
#include <rga/rga.h>

#include "common/log.h"

static const char *kTag = "RGA";

/**
 * @brief 把一块 MppBuffer 导入 RGA，得到 RGA 自己的 handle
 * @param[in] mppBuf  要导入的 buffer（DRM 或外部 dma-buf 导入的都行，要有 fd）
 * @return RGA 的 buffer handle；0 = 导入失败
 * @note 用完要 releasebuffer_handle(handle)，否则 RGA 驱动里的映射一直留着
 */
static rga_buffer_handle_t importMppBufferToRga(MppBuffer mppBuf) {
    // mpp_buffer_get_fd：这块 buffer 对应的 dma-buf fd（一个 fd 代表一块物理内存，RGA 驱动凭它找到这块内存）
    const int dmaFd = mpp_buffer_get_fd(mppBuf);
    // mpp_buffer_get_size：这块 buffer 一共多少字节
    const int sizeBytes = static_cast<int>(mpp_buffer_get_size(mppBuf));
    // importbuffer_fd：告诉 RGA 驱动"以后用这块内存"，返回一个编号（handle）。后面 RGA 的操作都认 handle
    return importbuffer_fd(dmaFd, sizeBytes);
}

bool resizeNv12ByRga(const Nv12Picture &srcPicture, const Nv12Picture &dstPicture) {
    // 第 1 步 两块 buffer 都导入 RGA
    const rga_buffer_handle_t srcHandle = importMppBufferToRga(srcPicture.mppBuf);
    const rga_buffer_handle_t dstHandle = importMppBufferToRga(dstPicture.mppBuf);
    if (srcHandle == 0 || dstHandle == 0) {
        LOGE(kTag, "importbuffer_fd 失败：src handle %u，dst handle %u", srcHandle, dstHandle);
        if (dstHandle != 0) {
            releasebuffer_handle(dstHandle);
        }
        if (srcHandle != 0) {
            releasebuffer_handle(srcHandle);
        }
        return false;
    }

    // 第 2 步 描述画面：handle + 宽高 + 格式 + stride。RK_FORMAT_YCbCr_420_SP 就是 NV12（Y 平面 + UV 交错平面）
    const rga_buffer_t srcImage = wrapbuffer_handle(srcHandle, srcPicture.width, srcPicture.height,
                                                    RK_FORMAT_YCbCr_420_SP, srcPicture.horStride, srcPicture.verStride);
    const rga_buffer_t dstImage = wrapbuffer_handle(dstHandle, dstPicture.width, dstPicture.height,
                                                    RK_FORMAT_YCbCr_420_SP, dstPicture.horStride, dstPicture.verStride);

    // 第 3 步 imcheck：提交前检查参数（对齐、缩放倍数、格式），不合法时返回原因，不会真的去跑硬件
    bool isResizeOk = false;
    const IM_STATUS checkRet = static_cast<IM_STATUS>(imcheck(srcImage, dstImage, {}, {}));
    if (checkRet != IM_STATUS_NOERROR) {
        LOGE(kTag, "imcheck: %s", imStrError(checkRet));
    } else {
        // 第 4 步 缩放：同步调用，返回时 RGA 已经写完 dst
        const IM_STATUS resizeRet = imresize(srcImage, dstImage);
        isResizeOk = resizeRet == IM_STATUS_SUCCESS;
        if (!isResizeOk) {
            LOGE(kTag, "imresize: %s", imStrError(resizeRet));
        }
    }

    // 第 5 步 释放 handle（只是解除 RGA 驱动里的映射，buffer 本身还归原来的主人）
    releasebuffer_handle(srcHandle);
    releasebuffer_handle(dstHandle);
    return isResizeOk;
}
