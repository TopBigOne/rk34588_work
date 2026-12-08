//
// Created by DEV on 2026/12/3.
//

#include "nv12_picture.h"

#include "common/log.h"
#include <cstring>
#include <numbers>

static const char* const kTag = "Nv12";

/**
 *
 * @param width
 * @param height
 * @return
 * @note  返回局部变量的值（拷贝）:返回值没有生命周期问题，危险的是返回局部变量的指针/引用。这段代码完全正确
 */
Nv12Picture makeAlignedNv12Picture(int width, int height) {
    //
    /**
    *int* foo() {
        int x = 42;
        return &x;  // ⚠️ 危险！x 在栈上，函数返回后销毁，指针悬空
    }
     *
     */
    Nv12Picture picture;
    picture.mppBuf    = nullptr;
    picture.width     = width;
    picture.height    = height;
    picture.horStride = ALIGN(width, 16);
    picture.verStride = ALIGN(height, 16);
    return picture;
}

MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup, Nv12Picture& picture) {
    const size_t frameSizeBytes = static_cast<size_t>(picture.horStride * picture.verStride * 3 / 2);
    picture.mppBuf              = nullptr;
    if (mpp_buffer_get(bufferGroup, &picture.mppBuf, frameSizeBytes) != MPP_OK) {
        LOGE(kTag, "mpp_buffer_get %zu 字节失败", frameSizeBytes);
        picture.mppBuf = nullptr;
        return nullptr;
    }
    return MppBufferPtr(picture.mppBuf);
}

/**
 * @brief 用解码好的帧填 Nv12Picture：buffer、宽高、stride 都从帧里读出来
 * @param decodedFrame [in] 解码器交出来的一帧（mpp_frame 句柄），必须带 buffer，不能是只带 EOS 的空帧
 * @param picture [out] 填好的画面描述；返回 false 时内容不确定，不要用
 * @return true = 成功；false = 帧不是 NV12（MPP_FMT_YUV420SP），或者帧里没有 buffer（原因已经打印）
 * @note 不拷贝像素：picture.mppBuf 直接指向解码帧原来的那块 buffer。
 *       picture 不负责释放这块 buffer，它跟着解码帧走，帧释放（mpp_frame_deinit）以后 picture 就不能再用
 */
bool fillNv12Picture(MppFrame decodedFrame, Nv12Picture& picture) {
    // step 1: 查格式
    auto frameFmt    = mpp_frame_get_fmt(decodedFrame);
    const int pixFmt = frameFmt & MPP_FRAME_FMT_MASK;
    if (pixFmt != MPP_FMT_YUV420SP) {
        LOGE(kTag, "解码帧不是 NV12：fmt = 0x%x", static_cast<unsigned>(frameFmt));
        return false;
    }

    // step 2: 取buffer
    auto frameBuffer = mpp_frame_get_buffer(decodedFrame);
    if (!frameBuffer) {
        LOGE(kTag, "解码帧没有 buffer（只带 EOS 的空帧不该走到这里）");
        return false;
    }
    picture.mppBuf    = frameBuffer;
    picture.width     = static_cast<int>(mpp_frame_get_width(decodedFrame));
    picture.height    = static_cast<int>(mpp_frame_get_height(decodedFrame));
    picture.verStride = static_cast<int>(mpp_frame_get_ver_stride(decodedFrame));
    picture.horStride = static_cast<int>(mpp_frame_get_hor_stride(decodedFrame));
    return true;
}

/**
 * @brief 用 CPU 把整张 NV12 画面的像素涂黑：Y 平面写 16，UV 平面写 128
 * @param picture [in] 要涂黑的画面；picture.mppBuf 必须已经有 buffer。函数改的是 buffer 里的像素，picture 的字段不变
 * @return true = 成功；false = mpp_buffer_get_ptr 拿不到 CPU 地址（原因已经打印）
 * @note 写的范围是 horStride × verStride 的 Y 平面，加上紧跟在后面、大小为它一半的 UV 平面，stride 留白的部分也一起涂黑。
 *       CPU 写之前调 mpp_buffer_sync_begin、写之后调 mpp_buffer_sync_end，让 RGA、编码器这些硬件读到 CPU 刚写的内容
 */
bool paintNv12PictureToBlack(const Nv12Picture& picture) {
    auto* frameStart = static_cast<uint8_t*>(mpp_buffer_get_ptr(picture.mppBuf));
    if (!frameStart) {
        LOGE(kTag, "mpp_buffer_get_ptr 失败");
        return false;
    }
    //|-------------------------------------+
    //|牢记：                                |
    //|    CPU 写之前要：sync_begin()         |
    //|    CPU 写之后要：sync_end()           |
    //|-------------------------------------+
    mpp_buffer_sync_begin(picture.mppBuf);
    const size_t yPlaneSizeBytes = static_cast<size_t>(picture.horStride) * picture.verStride;
    //  Y plane： 是 BT.601 有限范围（TV range）里的"最黑"，不是 0
    // H.264 解码出来的视频默认用有限范围（limited range，也叫 TV range）。在这个范围里，Y 只用 16～235：16 是黑，235
    // 是白；UV 只用 16～240，128 表示没有颜色。 显示时，16 会被映射成屏幕上的纯黑。写 0 也能显示成黑色，但 0
    // 已经超出了规定的范围，所以按规范要填 16。
    memset(frameStart, 16, yPlaneSizeBytes); // todo 为啥是16？
    // uv plane：紧跟在 Y 平面后面，大小是 Y 的一半（UV 是 2×2 个像素共用一组）；128 表示"没有颜色"
    memset(frameStart + yPlaneSizeBytes, 128, yPlaneSizeBytes / 2);
    mpp_buffer_sync_end(picture.mppBuf);
    return true;
}
