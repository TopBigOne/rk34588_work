#include "video/frame_buffer_mode/external/external_drm_dumb_frame_buffer_mode.h"

#include <cerrno>         // errno
#include <cstdint>        // uint32_t
#include <cstring>        // strerror
#include <drm/drm.h>      // DRM_IOCTL_PRIME_HANDLE_TO_FD、struct drm_prime_handle、DRM_CLOEXEC、DRM_RDWR
#include <drm/drm_mode.h> // struct drm_mode_create_dumb、struct drm_mode_destroy_dumb
#include <fcntl.h>        // open、O_RDWR、O_CLOEXEC
#include <sys/ioctl.h>    // ioctl
#include <unistd.h>       // close

#include "common/log.h"

// 匿名命名空间：里面的东西只在本文件里能用（作用和以前在前面加 static 一样）
namespace {
    const char *const kTag = "ExternalDrmDumbFrameBufferMode";
} // namespace

/**
 * @brief 析构
 * @return 无
 * @note 只关 DRM 设备 fd；dma-buf fd 由父类 ExternalFrameBufferMode 的析构关
 */
ExternalDrmDumbFrameBufferMode::~ExternalDrmDumbFrameBufferMode() {
    if (drmCardFd >= 0) {
        close(drmCardFd);
    }
}

/**
 * @brief 短名字
 * @return "纯外部分配（DRM dumb）"
 * @note 无
 */
const char *ExternalDrmDumbFrameBufferMode::getTitle() const {
    return "纯外部分配（DRM dumb）";
}

/**
 * @brief 说明
 * @return 说明文字
 * @note 无
 */
const char *ExternalDrmDumbFrameBufferMode::getDescription() const {
    return "我们打开 /dev/dri/card0，用 MODE_CREATE_DUMB 分配 24 块 dumb buffer，"
           "PRIME 导出成 dma-buf fd，commit 进外部组。显示系统常用这种内存做零拷贝。";
}

/**
 * @brief 命令行名字
 * @return "ext-drm-dumb"
 * @note 无
 */
const char *ExternalDrmDumbFrameBufferMode::getCommandLineName() const {
    return "ext-drm-dumb";
}

/**
 * @brief 谁分配
 * @return 说明文字
 * @note 无
 */
std::string ExternalDrmDumbFrameBufferMode::getAllocatorName() const {
    return std::string("DRM dumb ") + kDrmCardPath + "（我们分配、commit 进外部组）";
}

/**
 * @brief 打开 DRM 设备
 * @return true = 打开了
 * @note /dev/dri/card0 是显示控制器（VOP）的设备。dumb buffer 的 ioctl 要读写权限，所以 O_RDWR
 */
bool ExternalDrmDumbFrameBufferMode::openAllocatorDeviceIfNeeded() {
    if (drmCardFd >= 0) {
        return true;
    }
    drmCardFd = open(kDrmCardPath, O_RDWR | O_CLOEXEC);
    if (drmCardFd < 0) {
        LOGE(kTag, "打不开 %s：%s", kDrmCardPath, strerror(errno));
        return false;
    }
    return true;
}

/**
 * @brief 分配一块 dumb buffer 并导出成 dma-buf fd
 * @param[in]  bufferSizeBytes  字节数
 * @param[out] outputDmaBufFd   fd
 * @param[out] outputSizeBytes  实际大小（按行对齐，可能比要求的大）
 * @return true = 成功
 * @note 第 1 步 CREATE_DUMB 得到 GEM handle；第 2 步 PRIME 导出 fd；第 3 步 DESTROY_DUMB 放掉 handle（内存由 fd 撑着）
 */
bool ExternalDrmDumbFrameBufferMode::allocOneDmaBuf(size_t bufferSizeBytes, int &outputDmaBufFd,
                                                    size_t &outputSizeBytes) {
    // 第 1 步 dumb buffer 是按"图像"要的：宽 × 高 × 每像素位数。我们只要一块够大的内存，
    //   所以按 bpp = 8（每像素 1 字节）、每行 kRowBytes 字节来要，行数 = 字节数 ÷ 每行字节数（向上取整）。
    //   struct drm_mode_create_dumb（drm/drm_mode.h）：
    //     width / height / bpp  输入：宽（像素）、高（行）、每像素几位
    //     handle                输出：GEM handle，只在这个 DRM fd 里有效的一个编号（不是文件描述符）
    //     pitch                 输出：每行实际多少字节（驱动可能按 64 字节等对齐，比 width × bpp / 8 大）
    //     size                  输出：一共多少字节 = pitch × height
    constexpr uint32_t kRowBytes = 4096;
    struct drm_mode_create_dumb createDumb = {};
    createDumb.width = kRowBytes;
    createDumb.height = static_cast<uint32_t>((bufferSizeBytes + kRowBytes - 1) / kRowBytes);
    createDumb.bpp = 8;
    if (ioctl(drmCardFd, DRM_IOCTL_MODE_CREATE_DUMB, &createDumb) < 0) {
        LOGE(kTag, "DRM_IOCTL_MODE_CREATE_DUMB %zu 字节失败：%s", bufferSizeBytes, strerror(errno));
        return false;
    }

    // 第 2 步 PRIME：DRM 里"把 GEM handle 导出成 dma-buf fd"的机制。导出后别的驱动（MPP、RGA）才能用这块内存。
    //   struct drm_prime_handle：handle 输入；flags 输入，给新 fd 设的标志（DRM_RDWR = 可读写 mmap）；fd 输出
    struct drm_prime_handle primeHandle = {};
    primeHandle.handle = createDumb.handle;
    primeHandle.flags = DRM_CLOEXEC | DRM_RDWR;
    const int exportRet = ioctl(drmCardFd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &primeHandle);
    const int exportErrno = errno; // 下面的 ioctl 可能改掉 errno，先存下来

    // 第 3 步 不管导出成没成功，GEM handle 都不再需要：导出成功时 dma-buf fd 也引用着这块内存，
    //   handle 放掉以后内存还在，等 fd 关掉才回收；导出失败时放掉 handle 内存就回收了，不会漏
    struct drm_mode_destroy_dumb destroyDumb = {};
    destroyDumb.handle = createDumb.handle;
    ioctl(drmCardFd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroyDumb);

    if (exportRet < 0) {
        LOGE(kTag, "DRM_IOCTL_PRIME_HANDLE_TO_FD 失败：%s", strerror(exportErrno));
        return false;
    }
    outputDmaBufFd = primeHandle.fd;
    outputSizeBytes = static_cast<size_t>(createDumb.size);
    return true;
}
