// 来源：1_base_work/day4_rga/src/camera/camera_capture.cpp；按 Day 5 起的命名规范整理
#include "camera/camera_capture.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "common/log.h"

static const char *const kTag = "Camera";
// 采集、多平面（RK3588 的 ISP 节点只支持 MPLANE）
static constexpr v4l2_buf_type kBufType = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;

/**
 * @brief ioctl 被信号打断（EINTR）时重试
 * @return ioctl 的返回值：0 = 成功，-1 = 失败（看 errno）
 */
static int ioctlRetryOnInterrupt(int fd, unsigned long request, void *argument) {
    int ret;
    do {
        ret = ioctl(fd, request, argument);
    } while (ret == -1 && errno == EINTR);
    return ret;
}

bool CameraCapture::openAndStart(const char *devicePath, int requestedWidth, int requestedHeight) {
    // 第 1 步 打开节点
    videoFd = open(devicePath, O_RDWR | O_CLOEXEC);
    if (videoFd < 0) {
        LOGE(kTag, "open %s: %s", devicePath, strerror(errno));
        return false;
    }

    // 第 2 步 设置格式 NV12（1 个 plane），再读回驱动实际给的
    v4l2_format format = {};
    format.type = kBufType;
    format.fmt.pix_mp.width = requestedWidth;
    format.fmt.pix_mp.height = requestedHeight;
    format.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    format.fmt.pix_mp.field = V4L2_FIELD_NONE;
    format.fmt.pix_mp.num_planes = 1;
    if (ioctlRetryOnInterrupt(videoFd, VIDIOC_S_FMT, &format) == -1 ||
        ioctlRetryOnInterrupt(videoFd, VIDIOC_G_FMT, &format) == -1) {
        LOGE(kTag, "VIDIOC_S_FMT / G_FMT: %s", strerror(errno));
        return false;
    }
    width = static_cast<int>(format.fmt.pix_mp.width);
    height = static_cast<int>(format.fmt.pix_mp.height);
    horStride = static_cast<int>(format.fmt.pix_mp.plane_fmt[0].bytesperline);
    const unsigned int sizeImageBytes = format.fmt.pix_mp.plane_fmt[0].sizeimage;
    if (format.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12 || format.fmt.pix_mp.num_planes != 1 || horStride <= 0) {
        LOGE(kTag, "驱动没有给 1 个 plane 的 NV12");
        return false;
    }
    // V4L2 不直接给 Y 平面有几行：NV12 一帧 = horStride × verStride × 3/2 字节，反推出 verStride
    verStride = static_cast<int>(sizeImageBytes / horStride * 2 / 3);
    LOGI(kTag, "%s: %dx%d NV12，stride %dx%d，sizeimage %u", devicePath, width, height, horStride, verStride,
         sizeImageBytes);

    // 第 3 步 申请 4 块 buffer（内存在内核里）
    v4l2_requestbuffers requestBufs = {};
    requestBufs.count = kBufCount;
    requestBufs.type = kBufType;
    requestBufs.memory = V4L2_MEMORY_MMAP;
    if (ioctlRetryOnInterrupt(videoFd, VIDIOC_REQBUFS, &requestBufs) == -1 || requestBufs.count != kBufCount) {
        LOGE(kTag, "VIDIOC_REQBUFS：要 %d 块，给了 %u 块，%s", kBufCount, requestBufs.count, strerror(errno));
        return false;
    }

    // 第 4 步 每块：QUERYBUF 拿长度 → EXPBUF 导出成 dma-buf fd → 导入成 MppBuffer（不分配新内存）
    for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
        v4l2_plane planes[1] = {};
        v4l2_buffer v4l2Buf = {};
        v4l2Buf.type = kBufType;
        v4l2Buf.memory = V4L2_MEMORY_MMAP;
        v4l2Buf.index = bufIndex;
        v4l2Buf.m.planes = planes;
        v4l2Buf.length = 1;
        if (ioctlRetryOnInterrupt(videoFd, VIDIOC_QUERYBUF, &v4l2Buf) == -1) {
            LOGE(kTag, "VIDIOC_QUERYBUF %d: %s", bufIndex, strerror(errno));
            return false;
        }
        v4l2_exportbuffer exportBuf = {};
        exportBuf.type = kBufType; // buffer 类型，内核用它找到对应的队列，必须和 REQBUFS 时一样
        exportBuf.index = bufIndex;
        exportBuf.plane = 0; // 第几个 plane：NV12 单 plane，只有第 0 个
        exportBuf.flags = O_CLOEXEC;
        if (ioctlRetryOnInterrupt(videoFd, VIDIOC_EXPBUF, &exportBuf) == -1) {
            LOGE(kTag, "VIDIOC_EXPBUF %d: %s", bufIndex, strerror(errno));
            return false;
        }
        cameraBufs[bufIndex].dmaFd = exportBuf.fd; // 析构时 close

        MppBufferInfo bufInfo = {};
        bufInfo.type = MPP_BUFFER_TYPE_EXT_DMA;
        bufInfo.fd = exportBuf.fd;
        bufInfo.size = planes[0].length;
        bufInfo.index = bufIndex;
        if (mpp_buffer_import(&cameraBufs[bufIndex].mppBuffer, &bufInfo) != MPP_OK) {
            LOGE(kTag, "mpp_buffer_import %d 失败", bufIndex);
            return false;
        }
    }

    // 第 5 步 4 块空 buffer 全部入队，再开始采集
    for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
        if (!queueBuffer(bufIndex)) {
            return false;
        }
    }
    v4l2_buf_type bufType = kBufType;
    if (ioctlRetryOnInterrupt(videoFd, VIDIOC_STREAMON, &bufType) == -1) {
        LOGE(kTag, "VIDIOC_STREAMON: %s", strerror(errno));
        return false;
    }
    isStreaming = true;
    return true;
}

bool CameraCapture::queueBuffer(int bufIndex) {
    v4l2_plane planes[1] = {};
    v4l2_buffer v4l2Buf = {};
    v4l2Buf.type = kBufType;
    v4l2Buf.memory = V4L2_MEMORY_MMAP;
    v4l2Buf.index = bufIndex;
    v4l2Buf.m.planes = planes;
    v4l2Buf.length = 1;
    if (ioctlRetryOnInterrupt(videoFd, VIDIOC_QBUF, &v4l2Buf) == -1) {
        LOGE(kTag, "VIDIOC_QBUF %d: %s", bufIndex, strerror(errno));
        return false;
    }
    return true;
}

int CameraCapture::dequeueFilledBuffer() {
    v4l2_plane planes[1] = {};
    v4l2_buffer v4l2Buf = {};
    v4l2Buf.type = kBufType;
    v4l2Buf.memory = V4L2_MEMORY_MMAP;
    v4l2Buf.m.planes = planes;
    v4l2Buf.length = 1;
    if (ioctlRetryOnInterrupt(videoFd, VIDIOC_DQBUF, &v4l2Buf) == -1) {
        LOGE(kTag, "VIDIOC_DQBUF: %s", strerror(errno));
        return -1;
    }
    if (v4l2Buf.index >= static_cast<unsigned>(kBufCount)) {
        LOGE(kTag, "VIDIOC_DQBUF 返回的序号 %u 越界", v4l2Buf.index);
        return -1;
    }
    return static_cast<int>(v4l2Buf.index);
}

CameraCapture::~CameraCapture() {
    if (isStreaming) {
        v4l2_buf_type bufType = kBufType;
        ioctlRetryOnInterrupt(videoFd, VIDIOC_STREAMOFF, &bufType);
    }
    for (const CameraBuf &cameraBuf : cameraBufs) {
        if (cameraBuf.mppBuffer != nullptr) {
            mpp_buffer_put(cameraBuf.mppBuffer);
        }
        if (cameraBuf.dmaFd >= 0) {
            close(cameraBuf.dmaFd);
        }
    }
    if (videoFd >= 0) {
        close(videoFd);
    }
}
