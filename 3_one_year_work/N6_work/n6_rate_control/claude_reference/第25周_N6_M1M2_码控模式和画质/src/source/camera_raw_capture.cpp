#include "source/camera_raw_capture.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "common/file_ptr.h"
#include "common/log.h"
#include "common/time_utils.h"

static const char *const kTag = "RawCapture";
static const v4l2_buf_type kBufType = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
static constexpr int kBufCount = 4;

static int xioctl(int fd, unsigned long request, void *args) {
    int ret;
    do {
        ret = ioctl(fd, request, args);
    } while (ret == -1 && errno == EINTR);
    return ret;
}

namespace {

// 析构时按 STREAMOFF → munmap → close 的顺序收拾，任何一步失败 return 都不漏
class RawCameraSession {
public:
    ~RawCameraSession() {
        if (isStreaming) {
            v4l2_buf_type bufType = kBufType;
            xioctl(videoFd, VIDIOC_STREAMOFF, &bufType);
        }
        for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
            if (mmapAddresses[bufIndex] != MAP_FAILED) {
                munmap(mmapAddresses[bufIndex], mmapLengthBytes[bufIndex]);
            }
        }
        if (videoFd >= 0) {
            close(videoFd);
        }
    }

    bool openAndStart(const char *devicePath, int requestedWidth, int requestedHeight) {
        videoFd = open(devicePath, O_RDWR | O_CLOEXEC);
        if (videoFd < 0) {
            LOGE(kTag, "open %s：%s", devicePath, strerror(errno));
            return false;
        }

        // 第 1 步 设格式，再读回来看驱动实际给了什么
        v4l2_format format = {};
        format.type = kBufType;
        format.fmt.pix_mp.width = requestedWidth;
        format.fmt.pix_mp.height = requestedHeight;
        format.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
        format.fmt.pix_mp.field = V4L2_FIELD_NONE;
        format.fmt.pix_mp.num_planes = 1;
        if (xioctl(videoFd, VIDIOC_S_FMT, &format) == -1 || xioctl(videoFd, VIDIOC_G_FMT, &format) == -1) {
            LOGE(kTag, "S_FMT / G_FMT：%s", strerror(errno));
            return false;
        }
        width = static_cast<int>(format.fmt.pix_mp.width);
        height = static_cast<int>(format.fmt.pix_mp.height);
        horStride = static_cast<int>(format.fmt.pix_mp.plane_fmt[0].bytesperline);
        const unsigned int sizeImageBytes = format.fmt.pix_mp.plane_fmt[0].sizeimage;
        if (format.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12 || format.fmt.pix_mp.num_planes != 1 ||
            horStride < width) {
            LOGE(kTag, "驱动没有给 1 个 plane 的 NV12");
            return false;
        }
        if (width != requestedWidth || height != requestedHeight) {
            LOGE(kTag, "要 %dx%d，驱动给了 %dx%d", requestedWidth, requestedHeight, width, height);
            return false;
        }
        verStride = static_cast<int>(sizeImageBytes / horStride * 2 / 3); // 和 Day 4 一样从 sizeimage 反推
        LOGI(kTag, "%s：%dx%d NV12，bytesperline %d，verStride %d，sizeimage %u（行尾填充 %d 字节）", devicePath,
             width, height, horStride, verStride, sizeImageBytes, horStride - width);

        // 第 2 步 申请 buffer，逐个 mmap
        v4l2_requestbuffers requestBufs = {};
        requestBufs.count = kBufCount;
        requestBufs.type = kBufType;
        requestBufs.memory = V4L2_MEMORY_MMAP;
        if (xioctl(videoFd, VIDIOC_REQBUFS, &requestBufs) == -1 || requestBufs.count != kBufCount) {
            LOGE(kTag, "REQBUFS：要 %d 块，给了 %u 块：%s", kBufCount, requestBufs.count, strerror(errno));
            return false;
        }
        for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex) {
            v4l2_plane planes[1] = {};
            v4l2_buffer v4l2Buf = {};
            v4l2Buf.type = kBufType;
            v4l2Buf.memory = V4L2_MEMORY_MMAP;
            v4l2Buf.index = bufIndex;
            v4l2Buf.m.planes = planes;
            v4l2Buf.length = 1;
            if (xioctl(videoFd, VIDIOC_QUERYBUF, &v4l2Buf) == -1) {
                LOGE(kTag, "QUERYBUF %d：%s", bufIndex, strerror(errno));
                return false;
            }
            mmapLengthBytes[bufIndex] = planes[0].length;
            mmapAddresses[bufIndex] = mmap(nullptr, planes[0].length, PROT_READ, MAP_SHARED, videoFd,
                                           planes[0].m.mem_offset);
            if (mmapAddresses[bufIndex] == MAP_FAILED) {
                LOGE(kTag, "mmap %d：%s", bufIndex, strerror(errno));
                return false;
            }
            if (!queueBuffer(bufIndex)) {
                return false;
            }
        }

        // 第 3 步 开始采集
        v4l2_buf_type bufType = kBufType;
        if (xioctl(videoFd, VIDIOC_STREAMON, &bufType) == -1) {
            LOGE(kTag, "STREAMON：%s", strerror(errno));
            return false;
        }
        isStreaming = true;
        return true;
    }

    bool queueBuffer(int bufIndex) {
        v4l2_plane planes[1] = {};
        v4l2_buffer v4l2Buf = {};
        v4l2Buf.type = kBufType;
        v4l2Buf.memory = V4L2_MEMORY_MMAP;
        v4l2Buf.index = bufIndex;
        v4l2Buf.m.planes = planes;
        v4l2Buf.length = 1;
        if (xioctl(videoFd, VIDIOC_QBUF, &v4l2Buf) == -1) {
            LOGE(kTag, "QBUF %d：%s", bufIndex, strerror(errno));
            return false;
        }
        return true;
    }

    // 返回填好画面的 buffer 序号；-1 = 出错
    int dequeueFilledBuffer() {
        v4l2_plane planes[1] = {};
        v4l2_buffer v4l2Buf = {};
        v4l2Buf.type = kBufType;
        v4l2Buf.memory = V4L2_MEMORY_MMAP;
        v4l2Buf.m.planes = planes;
        v4l2Buf.length = 1;
        if (xioctl(videoFd, VIDIOC_DQBUF, &v4l2Buf) == -1) {
            LOGE(kTag, "DQBUF：%s", strerror(errno));
            return -1;
        }
        if (v4l2Buf.index >= static_cast<unsigned int>(kBufCount)) {
            LOGE(kTag, "DQBUF 序号 %u 越界", v4l2Buf.index);
            return -1;
        }
        return static_cast<int>(v4l2Buf.index);
    }

    // 去掉行尾填充，只写 width 字节一行
    bool writePackedFrame(int filledBufIndex, FILE *outputFile) const {
        const uint8_t *frameStart = static_cast<const uint8_t *>(mmapAddresses[filledBufIndex]);
        for (int row = 0; row < height; ++row) {
            if (fwrite(frameStart + static_cast<size_t>(row) * horStride, 1, width, outputFile) !=
                static_cast<size_t>(width)) {
                return false;
            }
        }
        const uint8_t *uvStart = frameStart + static_cast<size_t>(horStride) * verStride;
        for (int row = 0; row < height / 2; ++row) {
            if (fwrite(uvStart + static_cast<size_t>(row) * horStride, 1, width, outputFile) !=
                static_cast<size_t>(width)) {
                return false;
            }
        }
        return true;
    }

private:
    int videoFd = -1;
    bool isStreaming = false;
    void *mmapAddresses[kBufCount] = {MAP_FAILED, MAP_FAILED, MAP_FAILED, MAP_FAILED};
    size_t mmapLengthBytes[kBufCount] = {};
    int width = 0;
    int height = 0;
    int horStride = 0;
    int verStride = 0;
};

} // namespace

bool captureRawNv12ToFile(const char *devicePath, int requestedWidth, int requestedHeight, const char *outputPath,
                          int frameCount, int warmupFrameCount) {
    RawCameraSession cameraSession;
    if (!cameraSession.openAndStart(devicePath, requestedWidth, requestedHeight)) {
        return false;
    }
    FilePtr outputFilePtr(fopen(outputPath, "wb"));
    if (!outputFilePtr) {
        LOGE(kTag, "打开 %s 失败：%s", outputPath, strerror(errno));
        return false;
    }

    const double startMs = getNowMs();
    int writtenFrameCount = 0;
    for (int dequeuedFrameCount = 0; writtenFrameCount < frameCount; ++dequeuedFrameCount) {
        const int filledBufIndex = cameraSession.dequeueFilledBuffer();
        if (filledBufIndex < 0) {
            return false;
        }
        if (dequeuedFrameCount >= warmupFrameCount) {
            if (!cameraSession.writePackedFrame(filledBufIndex, outputFilePtr.get())) {
                LOGE(kTag, "写第 %d 帧失败：%s", writtenFrameCount, strerror(errno));
                return false;
            }
            writtenFrameCount++;
        }
        if (!cameraSession.queueBuffer(filledBufIndex)) {
            return false;
        }
    }
    LOGI(kTag, "写了 %d 帧到 %s，用时 %.0f ms（含丢掉的 %d 帧）", writtenFrameCount, outputPath, getNowMs() - startMs,
         warmupFrameCount);
    return true;
}
