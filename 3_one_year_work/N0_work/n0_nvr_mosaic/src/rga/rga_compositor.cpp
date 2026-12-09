//
// Created by DEV on 2026/11/26.
//

#include "rga/rga_compositor.h"

#include "common/log.h"
#include <cstring> // memset：我们没直接用，是 RGA 的 imcheck 宏展开后用到的，不包含就编译报错（2026-12-09 实测）
#include <rga/im2d.h> // importbuffer_fd、wrapbuffer_handle、imcheck、improcess
#include <rga/rga.h> // RK_FORMAT_YCbCr_420_SP

static const char* const kTag = "RgaCompositor";

/**
 * @brief 把一块 MppBuffer 导入 RGA 驱动，换回一个 RGA 认识的 handle
 * @param[in] mppBuf  要导入的 buffer，必须是 DMA 内存（有 dma-buf fd）
 * @return RGA buffer handle；0 = 导入失败
 * @note 拿到的 handle 用完要 releasebuffer_handle，否则 RGA 驱动里一直记着这块内存。
 *       导入不复制数据，只是让 RGA 驱动通过 fd 找到同一块物理内存
 */
static rga_buffer_handle_t importMppBufferToRga(MppBuffer mppBuf) {
    // mpp_buffer_get_fd：这块 buffer 的 dma-buf fd（一个 fd 代表一块物理内存，可以在 MPP、RGA 之间传）
    const int dmaBufFd = mpp_buffer_get_fd(mppBuf);
    // mpp_buffer_get_size：这块 buffer 的大小，单位字节。RGA 用它检查读写会不会越界
    const int bufferSizeBytes = static_cast<int>(mpp_buffer_get_size(mppBuf));
    // importbuffer_fd(fd, 大小)：把 dma-buf 导入 RGA 驱动，返回 handle
    return importbuffer_fd(dmaBufFd, bufferSizeBytes);
}

/**
 * @brief 用 RGA handle 和画面的宽高、stride 算出 RGA 要的图像描述 rga_buffer_t
 * @param[in] rgaHandle  importMppBufferToRga 返回的 handle
 * @param[in] picture    画面的宽高、stride
 * @return 填好的 rga_buffer_t，不申请任何资源
 * @note wrapbuffer_handle 的最后两个参数是 wstride、hstride，对应我们的 horStride、verStride。
 *       源和目标都用各自的 stride：M1 实测 ch3 是 2304x1080，ch0 是 1920x1088
 */
static rga_buffer_t makeRgaBuffer(rga_buffer_handle_t rgaHandle, const Nv12Picture& picture) {
    // RK_FORMAT_YCbCr_420_SP：RGA 对 NV12 的叫法（Y 平面 + CbCr 交错的半平面）
    return wrapbuffer_handle(
        rgaHandle, picture.width, picture.height, RK_FORMAT_YCbCr_420_SP, picture.horStride, picture.verStride);
}

/**
 * @brief 把 PictureRect 换成 RGA 的矩形类型 im_rect
 * @param[in] rect  我们的矩形
 * @return 字段一样的 im_rect
 * @note 两个结构体字段意思一样，单独写一个函数，是为了 RGA 的类型不出现在 nv12_picture.h 里
 */
static im_rect makeImRect(const PictureRect& rect) {
    im_rect imRect;
    imRect.x      = rect.x;
    imRect.y      = rect.y;
    imRect.width  = rect.width;
    imRect.height = rect.height;
    return imRect;
}

/**
 * @brief 用 RGA 把 srcPicture 整帧缩放后，写进 dstPicture.mppBuf 那块内存里 dstRect 的范围（Y、UV 都写）
 * @param[in] srcPicture  源画面
 * @param[in] dstPicture  目标大图
 * @param[in] dstRect     大图里的格子
 * @return true = 成功；false = 失败
 * @note 第 1 步 导入两块 buffer；第 2 步 描述图像和矩形；第 3 步 imcheck；第 4 步 improcess；第 5 步 释放 handle。
 *       第 3、4 步失败也要走到第 5 步，所以没有提前 return。
 *       dstPicture 结构体本身不变（const&），变的只是 dstRect 范围内的像素；IM_SYNC，返回时已经写完。
 *       图：doc/img/m2/rga_paste_into_cell.svg
 *
 *
 *┌─────────────┬─────────────┐
 *│  格子 0      │  格子 1      │
 *│  ← ch0 贴    │  ← ch1 贴    │
 *├─────────────┼─────────────┤
 *│  格子 2      │  格子 3      │
 *│  ← ch2 贴    │  ← ch3 贴    │
 *└─────────────┴─────────────┘
 *
 *
 */
bool resizeNv12IntoRectByRga(const Nv12Picture& srcPicture, const Nv12Picture& dstPicture, const PictureRect& dstRect) {
    LOGD(kTag, "resizeNv12IntoRectByRga");
    LOGI(kTag, "                         (x,y)=%d,%d", dstRect.x, dstRect.y);
    // 第 1 步 两块 buffer 都导入 RGA。有一块失败就把另一块已导入的释放掉
    const rga_buffer_handle_t srcHandle = importMppBufferToRga(srcPicture.mppBuf);
    const rga_buffer_handle_t dstHandle = importMppBufferToRga(dstPicture.mppBuf);
    if (srcHandle == 0 || dstHandle == 0) {
        LOGE(kTag, "importbuffer_fd 失败：srcHandle=%d dstHandle=%d", static_cast<int>(srcHandle),
            static_cast<int>(dstHandle));
        if (srcHandle != 0) {
            releasebuffer_handle(srcHandle);
        }
        if (dstHandle != 0) {
            releasebuffer_handle(dstHandle);
        }
        return false;
    }

    // 第 2 步 描述图像和矩形。源矩形是整帧，目标矩形是一个格子；两个大小不一样，RGA 就会缩放
    const rga_buffer_t srcImage = makeRgaBuffer(srcHandle, srcPicture);
    const rga_buffer_t dstImage = makeRgaBuffer(dstHandle, dstPicture);
    const im_rect srcImRect     = makeImRect({0, 0, srcPicture.width, srcPicture.height});
    const im_rect dstImRect     = makeImRect(dstRect);

    // 第 3 步 imcheck：先检查格式、对齐、缩放倍数这些参数 RGA 支不支持，不动硬件。
    // 注意它成功时返回 IM_STATUS_NOERROR（= 2），和 improcess 成功时的 IM_STATUS_SUCCESS（=
    // 1）不是同一个值（im2d_type.h:276～277）
    bool isResizeOk             = false;
    const IM_STATUS checkStatus = imcheck(srcImage, dstImage, srcImRect, dstImRect);
    if (checkStatus != IM_STATUS_NOERROR) {
        LOGE(kTag, "imcheck：%s", imStrError(checkStatus));
    } else {
        // 第 4 步 improcess(源, 目标, 图案, 源矩形, 目标矩形, 图案矩形, 用法)：
        // 第 3 个参数"图案"（pat）是第三张输入图，做混合时才用，这里传空的 {}，图案矩形也传 {}。
        // IM_SYNC：同步执行，等 RGA 做完才返回，返回后目标 buffer 里已经是缩放好的画面
        const IM_STATUS processStatus = improcess(srcImage, dstImage, {}, srcImRect, dstImRect, {}, IM_SYNC);
        if (processStatus == IM_STATUS_SUCCESS) {
            isResizeOk = true;
        } else {
            LOGE(kTag, "improcess：%s", imStrError(processStatus));
        }
    }

    // 第 5 步 释放 handle：让 RGA 驱动忘掉这两块内存。内存本身还归原来的主人（解码器、拼图段），不会被释放
    releasebuffer_handle(srcHandle);
    releasebuffer_handle(dstHandle);
    return isResizeOk;
}
