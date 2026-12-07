// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/camera/camera_capture.cpp
// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/camera/camera_capture.cpp（再往前是 Day 4）
// 来源：1_base_work/day4_rga/src/camera/camera_capture.cpp（逻辑不变，只改名字）
#include "camera/camera_capture.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "common/log.h"

static const char *kTag = "Camera";
static constexpr v4l2_buf_type kBufType = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;

static int retryIoctl(int fd, unsigned long request, void *args) {
    int ret;
    do {
        ret = ioctl(fd, request, args);
    } while (ret == -1 && errno == EINTR);
    return ret;
}

bool CameraCapture::openAndStart(const char *devicePath, int requestedWidth, int requestedHeight) {
    // 第 1 步 打开设备
    videoFd = open(devicePath, O_RDWR | O_CLOEXEC);
    if (videoFd < 0) {
        LOGE(kTag, "open %s: %s", devicePath, strerror(errno));
        return false;
    }
    // 第 2 步 设置格式：NV12、单平面（mplane 接口但只有 1 个 plane）
    v4l2_format format = {};
    format.type = kBufType;
    format.fmt.pix_mp.width = requestedWidth;
    format.fmt.pix_mp.height = requestedHeight;
    format.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    format.fmt.pix_mp.field = V4L2_FIELD_NONE;
    format.fmt.pix_mp.num_planes = 1;
    if (retryIoctl(videoFd, VIDIOC_S_FMT, &format) == -1 || retryIoctl(videoFd, VIDIOC_G_FMT, &format) == -1) {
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
    // 驱动只给 bytesperline，不给行数：NV12 一帧 = horStride × verStride × 3 / 2
    verStride = static_cast<int>(sizeImageBytes / static_cast<unsigned int>(horStride) * 2 / 3);
    LOGI(kTag, "%s：%dx%d NV12，stride %dx%d，sizeimage %u", devicePath, width, height, horStride, verStride,
         sizeImageBytes);

    // 第 3 步 申请 4 块 buffer
    v4l2_requestbuffers requestBufs = {};
    requestBufs.count = kBufCount;
    requestBufs.type = kBufType;
    requestBufs.memory = V4L2_MEMORY_MMAP;
    if (retryIoctl(videoFd, VIDIOC_REQBUFS, &requestBufs) == -1 || requestBufs.count != kBufCount) {
        LOGE(kTag, "VIDIOC_REQBUFS：要 %d 块，给了 %u 块（%s）", kBufCount, requestBufs.count, strerror(errno));
        return false;
    }

    // 第 4 步 每块：QUERYBUF 拿大小 → EXPBUF 导出成 dma-buf fd → 导入成 MppBuffer
    for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
        v4l2_plane planes[1] = {};
        v4l2_buffer v4l2Buf = {};
        v4l2Buf.type = kBufType;
        v4l2Buf.memory = V4L2_MEMORY_MMAP;
        v4l2Buf.index = bufIndex;
        v4l2Buf.m.planes = planes;
        v4l2Buf.length = 1;
        if (retryIoctl(videoFd, VIDIOC_QUERYBUF, &v4l2Buf) == -1) {
            LOGE(kTag, "VIDIOC_QUERYBUF %d: %s", bufIndex, strerror(errno));
            return false;
        }
        v4l2_exportbuffer exportBuf = {};
        exportBuf.index = bufIndex;
        exportBuf.type = kBufType;
        exportBuf.plane = 0;
        exportBuf.flags = O_CLOEXEC;
        if (retryIoctl(videoFd, VIDIOC_EXPBUF, &exportBuf) == -1) {
            LOGE(kTag, "VIDIOC_EXPBUF %d: %s", bufIndex, strerror(errno));
            return false;
        }
        cameraBufs[bufIndex].dmaFd = exportBuf.fd;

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

    // 第 5 步 4 块空 buffer 全部交给驱动，再开始采集
    for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
        if (!queueBuffer(bufIndex)) {
            return false;
        }
    }
    v4l2_buf_type bufType = kBufType;
    if (retryIoctl(videoFd, VIDIOC_STREAMON, &bufType) == -1) {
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
    if (retryIoctl(videoFd, VIDIOC_QBUF, &v4l2Buf) == -1) {
        LOGE(kTag, "VIDIOC_QBUF %d: %s", bufIndex, strerror(errno));
        return false;
    }
    return true;
}

int CameraCapture::dequeueFilledBuffer(int64_t &captureTimeUs) {
    v4l2_plane planes[1] = {};
    v4l2_buffer v4l2Buf = {};
    v4l2Buf.type = kBufType;
    v4l2Buf.memory = V4L2_MEMORY_MMAP;
    v4l2Buf.m.planes = planes;
    v4l2Buf.length = 1;
    if (retryIoctl(videoFd, VIDIOC_DQBUF, &v4l2Buf) == -1) {
        LOGE(kTag, "VIDIOC_DQBUF: %s", strerror(errno));
        return -1;
    }
    if (v4l2Buf.index >= kBufCount) {
        LOGE(kTag, "VIDIOC_DQBUF 返回的序号 %u 越界", v4l2Buf.index);
        return -1;
    }
    // v4l2Buf.timestamp 是 struct timeval（秒 tv_sec + 微秒 tv_usec），DQBUF 时驱动填好：这一帧采集完成的时间
    captureTimeUs = static_cast<int64_t>(v4l2Buf.timestamp.tv_sec) * 1000000 + v4l2Buf.timestamp.tv_usec;
    return static_cast<int>(v4l2Buf.index);
}

CameraCapture::~CameraCapture() {
    if (isStreaming) {
        v4l2_buf_type bufType = kBufType;
        retryIoctl(videoFd, VIDIOC_STREAMOFF, &bufType);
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
