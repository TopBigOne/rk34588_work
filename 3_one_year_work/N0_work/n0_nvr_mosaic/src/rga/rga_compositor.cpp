//
// Created by DEV on 2026/11/26.
//

#include "rga/rga_compositor.h"

#include <common/log.h>
#include <cstring>
#include <rga/im2d.h>
#include <rga/rga.h>

//  /kəm'pɑːzɪtər/:排序
static const char* const kTag = "RgaCompositor";

static rga_buffer_handle_t importMppBufferToRga(MppBuffer mppBuf) {
    int dmaBufFd              = mpp_buffer_get_fd(mppBuf);
    const int bufferSizeBytes = static_cast<int>(mpp_buffer_get_size(mppBuf));
    return importbuffer_fd(dmaBufFd, bufferSizeBytes);
}

static rga_buffer_t wrapNv12Picture(rga_buffer_handle_t handle, const Nv12Picture& picture) {
    return wrapbuffer_handle(
        handle, picture.width, picture.height, RK_FORMAT_YCbCr_420_SP, picture.horStride, picture.verStride);
}

static im_rect toImRect(const PictureRect& rect) {
    im_rect imRect;
    imRect.x      = rect.x;
    imRect.y      = rect.y;
    imRect.width  = rect.width;
    imRect.height = rect.height;
    return imRect;
}

bool resizeNv12IntoRectByRga(const Nv12Picture& srcPicture, const Nv12Picture& dstPicture, const PictureRect& dstRect) {
    // step 1:
    rga_buffer_handle_t srcHandle = importMppBufferToRga(srcPicture.mppBuf);
    rga_buffer_handle_t dstHandle = importMppBufferToRga(dstPicture.mppBuf);
    if (srcHandle == 0 || dstHandle == 0) {
        if (srcHandle != 0) {
            releasebuffer_handle(srcHandle);
        }
        if (dstHandle != 0) {
            releasebuffer_handle(dstHandle);
        }
        return false;
    }

    // step 2:
    rga_buffer_t srcImage   = wrapNv12Picture(srcHandle, srcPicture);
    rga_buffer_t dstImage   = wrapNv12Picture(dstHandle, dstPicture);
    const im_rect srcImRect = toImRect({0, 0, srcPicture.width, srcPicture.height});
    const im_rect dstImRect = toImRect(dstRect);

    // step 3:

    bool isCompressOk           = false;
    const IM_STATUS checkStatus = imcheck(srcImage, dstImage, srcImRect, dstImRect);
    if (checkStatus != IM_STATUS_NOERROR) {
        LOGE(kTag, " imcheck: %s", imStrError(checkStatus));
    } else {
        // step 4:
        const IM_STATUS processStatus = improcess(srcImage, dstImage, {}, srcImRect, dstImRect, {}, IM_SYNC);
        if (processStatus == IM_STATUS_SUCCESS) {
            isCompressOk = true;
        } else {
            LOGE(kTag, "improcess : %s", imStrError(processStatus));
        }
    }
    // step :release
    releasebuffer_handle(srcHandle);
    releasebuffer_handle(dstHandle);
    return isCompressOk;
}
