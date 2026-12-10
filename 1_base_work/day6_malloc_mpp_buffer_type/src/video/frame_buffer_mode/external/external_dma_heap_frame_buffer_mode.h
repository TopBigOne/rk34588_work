#pragma once

#include <string>

#include "video/frame_buffer_mode/external/external_frame_buffer_mode.h"

/**
 * @brief 配置 3 纯外部分配 —— dma-heap：我们从 /dev/dma_heap 分配 dma-buf，commit 进外部组
 * @note 和配置 4 的差别只有两步：打开 /dev/dma_heap/<heap 名>；一次 DMA_HEAP_IOCTL_ALLOC 直接拿到 dma-buf fd
 */
class ExternalDmaHeapFrameBufferMode : public ExternalFrameBufferMode {
public:
    /**
     * @brief 析构：close heap 设备 fd
     * @return 无
     * @note 先于父类析构运行；dma-buf 一旦分配出来就不依赖 heap fd，先关 heap fd 没关系
     */
    ~ExternalDmaHeapFrameBufferMode() override;

    FrameBufferModeKind getKind() const override { return FrameBufferModeKind::ExternalDmaHeap; }
    const char *getTitle() const override;
    const char *getDescription() const override;
    const char *getCommandLineName() const override;
    std::string getAllocatorName() const override;

protected:
    bool openAllocatorDeviceIfNeeded() override;
    bool allocOneDmaBuf(size_t bufferSizeBytes, int &outputDmaBufFd, size_t &outputSizeBytes) override;

private:
    int heapFd = -1;            // 打开的 /dev/dma_heap/xxx；-1 = 还没打开
    std::string openedHeapPath; // 实际打开成功的 heap 路径，给界面显示

    // 按顺序试：先试不带 CPU 缓存的 system-uncached（解码器写、RGA 读，CPU 不碰，不用缓存也就不用同步缓存），
    // 没有再用 system。板子上实际有哪些 heap 要上板 ls /dev/dma_heap/ 确认（写代码时板子没连上，没核对）
    static constexpr const char *kHeapCandidatePaths[] = {"/dev/dma_heap/system-uncached", "/dev/dma_heap/system"};
};
