//
// Created by DEV on 2026/12/3.
//

#include "common/nv12_picture.h"

#include "common/log.h"
#include <cstdint> // uint8_t
#include <cstring> // memset

static const char* const kTag = "Nv12";

/**
 * @brief 算出一帧宽高对齐到 16 的 NV12 画面描述，不申请 buffer
 * @param[in] width   画面宽，单位像素
 * @param[in] height  画面高，单位像素
 * @return 填好宽高、stride 的 Nv12Picture，mppBuf 是 nullptr
 * @note 返回的是局部变量的值（拷贝一份给调用者），没有生命周期问题；
 *       危险的是返回局部变量的指针或引用（函数返回后局部变量就销毁了，指针悬空）
 */
Nv12Picture makeAlignedNv12Picture(int width, int height) {
    Nv12Picture picture;
    picture.mppBuf    = nullptr; // 只算描述，buffer 由 allocNv12Buffer 申请
    picture.width     = width;
    picture.height    = height;
    picture.horStride = ALIGN(width, 16);
    picture.verStride = ALIGN(height, 16);
    return picture;
}

/**
 * @brief 从 buffer 组申请一块正好放得下 picture 的 NV12 buffer，并把它记到 picture.mppBuf
 * @param[in]     bufferGroup  从哪个 buffer 组申请
 * @param[in,out] picture      [in] 用 horStride、verStride 算大小；[out] 成功时 mppBuf 指向新 buffer，失败时是 nullptr
 * @return 新 buffer 的 MppBufferPtr；失败返回空的 MppBufferPtr（已打印原因）
 * @note 同一块 buffer 现在有两个地方记着：MppBufferPtr 负责释放，picture.mppBuf 只是借用
 */
MppBufferPtr allocNv12Buffer(MppBufferGroup bufferGroup, Nv12Picture& picture) {
    // NV12 一帧的大小：Y 平面 horStride × verStride，UV 平面是它的一半，加起来 × 3 / 2
    const size_t frameSizeBytes = static_cast<size_t>(picture.horStride * picture.verStride * 3 / 2);
    picture.mppBuf              = nullptr;
    // mpp_buffer_get：从 bufferGroup 里拿一块至少 frameSizeBytes 字节的 buffer，句柄写进第 2 个参数。
    // 组里有空闲的就直接复用，没有就新申请一块（internal 模式的组由 MPP 自己分配内存）
    if (mpp_buffer_get(bufferGroup, &picture.mppBuf, frameSizeBytes) != MPP_OK) {
        LOGE(kTag, "mpp_buffer_get %zu 字节失败", frameSizeBytes);
        picture.mppBuf = nullptr;
        return nullptr;
    }
    return MppBufferPtr(picture.mppBuf);
}

/**
 * @brief 用解码好的帧填 Nv12Picture：buffer、宽高、stride 都从帧里读出来
 * @param[in]  decodedFrame  解码器交出来的一帧（MppFrame 句柄），必须带 buffer，不能是只带 EOS 的空帧
 * @param[out] picture       填好的画面描述；返回 false 时内容不确定，不要用
 * @return true = 成功；false = 帧不是 NV12（MPP_FMT_YUV420SP），或者帧里没有 buffer（原因已经打印）
 * @note 不拷贝像素：picture.mppBuf 直接指向解码帧原来的那块 buffer。
 *       picture 不负责释放这块 buffer，它跟着解码帧走，帧释放（mpp_frame_deinit）以后 picture 就不能再用
 */
bool fillNv12Picture(MppFrame decodedFrame, Nv12Picture& picture) {
    // 第 1 步 查格式
    // mpp_frame_get_fmt 返回的值高位还带着别的标志（例如 FBC 压缩格式、大小端），
    // 和 MPP_FRAME_FMT_MASK（0x000fffff）按位与以后，剩下的才是像素格式本身（mpp_frame.h:188）
    const MppFrameFormat frameFormat = mpp_frame_get_fmt(decodedFrame);
    const int pixelFormat            = frameFormat & MPP_FRAME_FMT_MASK;
    // MPP_FMT_YUV420SP 就是 NV12：Y 平面后面跟着 UV 交错的平面（SP = semi-planar，半平面）
    if (pixelFormat != MPP_FMT_YUV420SP) {
        LOGE(kTag, "解码帧不是 NV12：fmt = 0x%x", static_cast<unsigned>(frameFormat));
        return false;
    }

    // 第 2 步 取 buffer：画面像素所在的那块 MppBuffer。只带 EOS 标志的空帧没有 buffer，返回 nullptr
    MppBuffer frameBuffer = mpp_frame_get_buffer(decodedFrame);
    if (!frameBuffer) {
        LOGE(kTag, "解码帧没有 buffer（只带 EOS 的空帧不该走到这里）");
        return false;
    }

    // 第 3 步 填字段。width/height 是画面大小；hor/ver_stride 是解码器分配 buffer 时用的排布，
    // 不一定等于宽高对齐到 16：M1 实测 ch0 1920x1080 → stride 1920x1088，ch3 1920x1080 → stride 2304x1080（m1流程.md 的日志）
    picture.mppBuf    = frameBuffer;
    picture.width     = static_cast<int>(mpp_frame_get_width(decodedFrame));
    picture.height    = static_cast<int>(mpp_frame_get_height(decodedFrame));
    picture.horStride = static_cast<int>(mpp_frame_get_hor_stride(decodedFrame));
    picture.verStride = static_cast<int>(mpp_frame_get_ver_stride(decodedFrame));
    return true;
}

/**
 * @brief 用 CPU 把整张 NV12 画面的像素涂黑：Y 平面写 16，UV 平面写 128
 * @param[in] picture  要涂黑的画面；picture.mppBuf 必须已经有 buffer。函数改的是 buffer 里的像素，picture 的字段不变
 * @return true = 成功；false = mpp_buffer_get_ptr 拿不到 CPU 地址（原因已经打印）
 * @note 写的范围是 horStride × verStride 的 Y 平面，加上紧跟在后面、大小为它一半的 UV 平面，stride 留白的部分也一起涂黑。
 *       CPU 写之前调 mpp_buffer_sync_begin、写之后调 mpp_buffer_sync_end，让 RGA、编码器这些硬件读到 CPU 刚写的内容
 */
bool paintNv12PictureToBlack(const Nv12Picture& picture) {
    // 第 1 步 拿 CPU 能用的地址
    // mpp_buffer_get_ptr：返回这块 buffer 在本进程里的地址（MPP 内部第一次调用时用 mmap 把 DMA 内存映射进来，
    // 以后直接返回同一个地址）。失败返回 nullptr
    auto* frameStart = static_cast<uint8_t*>(mpp_buffer_get_ptr(picture.mppBuf));
    if (!frameStart) {
        LOGE(kTag, "mpp_buffer_get_ptr 失败");
        return false;
    }

    // 第 2 步 sync_begin：CPU 开始访问前调用。buffer 带 CPU cache 时，让 CPU 看到的内容和内存一致；
    // 不带 cache 的 buffer 直接返回 MPP_OK，什么都不做（mpp_buffer.cpp:293）
    mpp_buffer_sync_begin(picture.mppBuf);

    // 第 3 步 Y 平面写 16。H.264 解码出来的视频默认是有限范围（limited range，也叫 TV range）：
    // Y 只用 16～235，16 是黑、235 是白；UV 只用 16～240，128 表示没有颜色。显示时 16 被映射成屏幕上的纯黑。
    // 写 0 也能显示成黑色，但 0 已经超出了规定的范围，所以按规范填 16
    const size_t yPlaneSizeBytes = static_cast<size_t>(picture.horStride) * picture.verStride;
    memset(frameStart, 16, yPlaneSizeBytes);

    // 第 4 步 UV 平面写 128：紧跟在 Y 平面后面，大小是 Y 的一半（UV 是 2×2 个像素共用一组）
    memset(frameStart + yPlaneSizeBytes, 128, yPlaneSizeBytes / 2);

    // 第 5 步 sync_end：CPU 访问结束，和 sync_begin 成对调用。带 cache 时把 CPU cache 里刚写的内容刷回内存，
    // 后面 RGA、编码器直接读内存，才能读到黑色
    mpp_buffer_sync_end(picture.mppBuf);
    return true;
}
