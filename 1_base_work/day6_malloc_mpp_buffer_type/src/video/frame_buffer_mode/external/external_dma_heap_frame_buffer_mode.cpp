#include "video/frame_buffer_mode/external/external_dma_heap_frame_buffer_mode.h"

#include <cerrno>           // errno
#include <cstring>          // strerror
#include <fcntl.h>          // open、O_RDONLY、O_RDWR、O_CLOEXEC
#include <linux/dma-heap.h> // DMA_HEAP_IOCTL_ALLOC、struct dma_heap_allocation_data
#include <sys/ioctl.h>      // ioctl
#include <unistd.h>         // close

#include "common/log.h"

// 匿名命名空间：里面的东西只在本文件里能用（作用和以前在前面加 static 一样）
namespace {
    const char *const kTag = "ExternalDmaHeapFrameBufferMode";
} // namespace

/**
 * @brief 析构
 * @return 无
 * @note 只关 heap 设备 fd；dma-buf fd 由父类 ExternalFrameBufferMode 的析构关
 */
ExternalDmaHeapFrameBufferMode::~ExternalDmaHeapFrameBufferMode() {
    if (heapFd >= 0) {
        close(heapFd);
    }
}

/**
 * @brief 短名字
 * @return "纯外部分配（dma-heap）"
 * @note 无
 */
const char *ExternalDmaHeapFrameBufferMode::getTitle() const {
    return "纯外部分配（dma-heap）";
}

/**
 * @brief 说明
 * @return 说明文字
 * @note 无
 */
const char *ExternalDmaHeapFrameBufferMode::getDescription() const {
    return "我们打开 /dev/dma_heap/ 下的 heap，用 DMA_HEAP_IOCTL_ALLOC 分配 24 块 dma-buf，"
           "把 fd commit 进外部组交给解码器。内存归我们管，MPP 只是循环使用。";
}

/**
 * @brief 命令行名字
 * @return "ext-dma-heap"
 * @note 无
 */
const char *ExternalDmaHeapFrameBufferMode::getCommandLineName() const {
    return "ext-dma-heap";
}

/**
 * @brief 谁分配
 * @return 实际打开的 heap；还没打开时只写 "dma-heap"
 * @note 无
 */
std::string ExternalDmaHeapFrameBufferMode::getAllocatorName() const {
    const std::string heapName = openedHeapPath.empty() ? std::string("dma-heap") : "dma-heap " + openedHeapPath;
    return heapName + "（我们分配、commit 进外部组）";
}

/**
 * @brief 打开 heap
 * @return true = 打开了
 * @note 每个 heap 是 /dev/dma_heap/ 下的一个字符设备，名字就是 heap 的名字。按 kHeapCandidatePaths 的顺序试，用第一个能打开的
 */
bool ExternalDmaHeapFrameBufferMode::openAllocatorDeviceIfNeeded() {
    if (heapFd >= 0) {
        return true;
    }
    for (const char *heapPath : kHeapCandidatePaths) {
        // O_RDONLY 就够了：分配用的 ioctl 不需要写权限；O_CLOEXEC：程序 exec 别的程序时自动关掉，不漏给子进程
        heapFd = open(heapPath, O_RDONLY | O_CLOEXEC);
        if (heapFd >= 0) {
            openedHeapPath = heapPath;
            return true;
        }
        LOGW(kTag, "打不开 %s：%s，试下一个", heapPath, strerror(errno));
    }
    LOGE(kTag, "一个 dma-heap 都打不开");
    return false;
}

/**
 * @brief 分配一块：一次 ioctl 直接拿到 dma-buf fd
 * @param[in]  bufferSizeBytes  字节数
 * @param[out] outputDmaBufFd   fd
 * @param[out] outputSizeBytes  实际大小
 * @return true = 成功
 * @note heap 按页（4096 字节）分配，实际占用会向上取整到页，这里按要求的大小记
 */
bool ExternalDmaHeapFrameBufferMode::allocOneDmaBuf(size_t bufferSizeBytes, int &outputDmaBufFd,
                                                    size_t &outputSizeBytes) {
    // struct dma_heap_allocation_data（linux/dma-heap.h）：
    //   len         要多少字节（输入）
    //   fd          分配到的 dma-buf fd（输出，内核写回来）
    //   fd_flags    给新 fd 设的标志（输入）：O_RDWR = 以后可以按读写 mmap（MPP 取 CPU 地址时会 mmap）；O_CLOEXEC 同上
    //   heap_flags  给 heap 的额外标志（输入），现在内核没定义任何值，必须是 0
    struct dma_heap_allocation_data allocationData = {};
    allocationData.len = bufferSizeBytes;
    allocationData.fd_flags = O_RDWR | O_CLOEXEC;
    allocationData.heap_flags = 0;
    // ioctl(设备 fd, 命令, 参数结构体地址)：成功返回 0，结果写回 allocationData；失败返回 -1，原因在 errno
    if (ioctl(heapFd, DMA_HEAP_IOCTL_ALLOC, &allocationData) < 0) {
        LOGE(kTag, "DMA_HEAP_IOCTL_ALLOC %zu 字节失败：%s", bufferSizeBytes, strerror(errno));
        return false;
    }
    outputDmaBufFd = static_cast<int>(allocationData.fd);
    outputSizeBytes = bufferSizeBytes;
    return true;
}
