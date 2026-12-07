// 来源：1_base_work/day4_rga/src/common/nv12_picture.cpp（逻辑不变，只改函数名）
#include "common/nv12_picture.h"

#include "common/log.h"

static const char *kTag = "Nv12";

Nv12Picture makeAlignedNv12Picture(int width, int height) {
    return {.mppBuf = nullptr,
            .width = width,
            .height = height,
            .horStride = ALIGN(width, 16),
            .verStride = ALIGN(height, 16)};
}

MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup, Nv12Picture &picture) {
    // NV12 一帧的大小：Y 占 horStride × verStride，UV 占它的一半
    const size_t frameSizeBytes = static_cast<size_t>(picture.horStride) * picture.verStride * 3 / 2;
    picture.mppBuf = nullptr;
    if (mpp_buffer_get(bufferGroup, &picture.mppBuf, frameSizeBytes) != MPP_OK) {
        LOGE(kTag, "mpp_buffer_get %zu 字节失败", frameSizeBytes);
        picture.mppBuf = nullptr;
        return nullptr;
    }
    // 交给 MppBufferPtr 管：它离开作用域时调用 mpp_buffer_put（见 mpp_utils.h 的 MppBufferDeleter）
    return MppBufferPtr(picture.mppBuf);
}
