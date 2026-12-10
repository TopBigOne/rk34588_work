#pragma once

#include <vector>

#include "video/frame_buffer_mode/frame_buffer_mode.h"

/**
 * @brief 纯外部分配（《MPP 开发参考》3.3.2 模式三）的共同部分：抽象类，下面有 dma-heap 和 DRM dumb 两个子类
 *
 * 这一层定死的事（两种外部配置一样）：
 *   createGroup                 建“外部”组（mpp_buffer_group_get_external，类型 EXT_DMA）：组自己不分配，只登记
 *   setUpGroupMemory            打开分配器设备 → 分配 24 块 dma-buf → 逐块 mpp_buffer_commit
 *   releaseSelfAllocatedMemory  close 这 24 个 dma-buf fd
 *
 * 留给子类的两步（两种外部配置只差这两步）：
 *   openAllocatorDeviceIfNeeded  打开哪个设备：/dev/dma_heap/xxx 还是 /dev/dri/card0
 *   allocOneDmaBuf               怎么拿到一块 dma-buf fd：一次 DMA_HEAP_IOCTL_ALLOC，还是 CREATE_DUMB → PRIME 导出
 *
 * @note fd 归我们管：MPP 的 ext_dma 分配器 import 时不 dup，release 时只 munmap 不 close
 *       （allocator_ext_dma.c 第 74、123 行），所以一定要“先 put / clear 组，再 close fd”，父类的流程保证了这个顺序
 */
class ExternalFrameBufferMode : public FrameBufferMode {
public:
    /**
     * @brief 析构：先放掉组，再 close dma-buf fd
     * @return 无
     * @note 不能留给父类析构：父类析构跑的时候，本类的 dmaBufFds 已经销毁了（子类先析构）
     */
    ~ExternalFrameBufferMode() override;

    int getGroupLimitCount() const override;
    size_t getExternalAllocatedBytes() const override { return allocatedBytes; }

protected:
    bool createGroup(MppBufferGroup &outputGroup) final;
    bool setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) final;
    void releaseSelfAllocatedMemory() final;

    /**
     * @brief 【子类实现】打开分配用的设备文件；已经打开就直接返回 true
     * @return true = 打开了；false = 打不开（已打印原因）
     * @note 设备 fd 由子类拿着，子类析构时 close
     */
    virtual bool openAllocatorDeviceIfNeeded() = 0;

    /**
     * @brief 【子类实现】分配一块 dma-buf
     * @param[in]  bufferSizeBytes  至少多少字节
     * @param[out] outputDmaBufFd   分配到的 dma-buf fd，归本类（ExternalFrameBufferMode）close
     * @param[out] outputSizeBytes  实际大小（可能比要求的大）
     * @return true = 成功；false = 失败（已打印原因，没有留下要释放的东西）
     * @note 调用前 openAllocatorDeviceIfNeeded 已经成功
     */
    virtual bool allocOneDmaBuf(size_t bufferSizeBytes, int &outputDmaBufFd, size_t &outputSizeBytes) = 0;

private:
    std::vector<int> dmaBufFds;  // 我们分配、commit 进组的 dma-buf fd，每块一个
    size_t allocatedBytes = 0;   // 实际分配的字节数之和
};
