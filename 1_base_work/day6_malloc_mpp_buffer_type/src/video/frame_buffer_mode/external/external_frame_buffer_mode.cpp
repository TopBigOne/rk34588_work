#include "video/frame_buffer_mode/external/external_frame_buffer_mode.h"

#include <unistd.h> // close

#include "common/log.h"

// 匿名命名空间：里面的东西只在本文件里能用（作用和以前在前面加 static 一样）
namespace {
    const char *const kTag = "ExternalFrameBufferMode";
} // namespace

/**
 * @brief 析构
 * @return 无
 * @note releaseFrameBuffers：第 1 步 put 组，第 2 步 调 releaseSelfAllocatedMemory close fd。
 *       在析构函数里调用 virtual 函数，只会调到“正在析构的这一层”的版本，这里正好就是本类的 releaseSelfAllocatedMemory
 */
ExternalFrameBufferMode::~ExternalFrameBufferMode() {
    releaseFrameBuffers();
}

/**
 * @brief 块数上限
 * @return commit 进组的块数
 * @note 外部组里一共就这么多块，用光了解码器就等，所以不需要 limit_config
 */
int ExternalFrameBufferMode::getGroupLimitCount() const {
    return static_cast<int>(dmaBufFds.size());
}

/**
 * @brief 建一个外部组
 * @param[out] outputGroup  建好的组
 * @return true = 成功
 * @note mpp_buffer_group_get_external(&组, 类型)：“外部”组自己不分配内存，只登记别人 commit 进来的 buffer。
 *       类型写 EXT_DMA：表示 commit 进来的是普通的 dma-buf fd（dma-heap 分配的和 DRM PRIME 导出的都是 dma-buf，对 MPP 没区别）。
 *       commit 时 MPP 走 import 不走 alloc（mpp_buffer_impl.cpp 第 417～418 行）
 */
bool ExternalFrameBufferMode::createGroup(MppBufferGroup &outputGroup) {
    MPP_CHECK(mpp_buffer_group_get_external(&outputGroup, MPP_BUFFER_TYPE_EXT_DMA), false);
    return true;
}

/**
 * @brief 准备组里的内存：自己分配 24 块，逐块 commit
 * @param[in] frameGroup       外部组
 * @param[in] bufferSizeBytes  每块至少多少字节
 * @return true = 成功；false = 失败（已分配的全部 close）
 * @note 第 1 步 打开设备；第 2 步 分配；第 3 步 commit
 */
bool ExternalFrameBufferMode::setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) {
    // 第 1 步 打开分配器设备（子类：dma-heap 或 DRM），第一次用时打开，以后重用
    if (!openAllocatorDeviceIfNeeded()) {
        return false;
    }

    // 第 2 步 不经过 MPP，直接向内核要 kFrameBufferCount 块 dma-buf（子类决定怎么要）
    for (int bufferIndex = 0; bufferIndex < kFrameBufferCount; bufferIndex++) {
        int dmaBufFd = -1;
        size_t actualSizeBytes = 0;
        if (!allocOneDmaBuf(bufferSizeBytes, dmaBufFd, actualSizeBytes)) {
            LOGE(kTag, "第 %d 块分配失败（每块 %zu 字节）", bufferIndex, bufferSizeBytes);
            releaseSelfAllocatedMemory(); // 还没 commit，MPP 不引用，可以直接 close
            return false;
        }
        dmaBufFds.push_back(dmaBufFd);
        allocatedBytes += actualSizeBytes;
    }
    LOGI(kTag, "%s：分配了 %d 块，每块要求 %zu 字节，实际一共 %zu 字节", getAllocatorName().c_str(),
         kFrameBufferCount, bufferSizeBytes, allocatedBytes);

    // 第 3 步 mpp_buffer_commit(组, &信息)：把一块外部 buffer 登记进组，状态是"空闲"，解码器以后会拿去用。
    //   MppBufferInfo 的字段（mpp_buffer.h）：
    //     type   buffer 类型，和组的类型一致：EXT_DMA
    //     size   这块多大；写要求的大小（实际分配的可能大一点，多出来的不用）
    //     fd     dma-buf fd；MPP 不 dup、不 close，fd 归我们管
    //     ptr    CPU 地址；EXT_DMA 必须是 NULL（allocator_ext_dma.c 的 import 看到 ptr 不为空会报错），
    //            MPP 要 CPU 地址时（mpp_buffer_get_ptr）自己 mmap 这个 fd
    //     index  第几块，只是给人看的编号
    //   commit 失败时不在这里 close：组里可能已经登记了前几块，交给上层销毁时按“先 put 组、再 close”的顺序放
    for (size_t bufferIndex = 0; bufferIndex < dmaBufFds.size(); bufferIndex++) {
        MppBufferInfo commitInfo = {}; // = {}：所有字段先清零（hnd 等用不到的字段必须是 0）
        commitInfo.type = MPP_BUFFER_TYPE_EXT_DMA;
        commitInfo.size = bufferSizeBytes;
        commitInfo.fd = dmaBufFds[bufferIndex];
        commitInfo.ptr = nullptr;
        commitInfo.index = static_cast<int>(bufferIndex);
        MPP_CHECK(mpp_buffer_commit(frameGroup, &commitInfo), false);
    }
    return true;
}

/**
 * @brief close 所有 dma-buf fd
 * @return 无
 * @note close(dma-buf fd)：这个 fd 对这块内存的引用没了；别处如果还有引用（比如 MPP mmap 着还没 munmap），
 *       内存要等它们也放掉才回收，不会出现"内存被抽走"的情况。可以重复调用
 */
void ExternalFrameBufferMode::releaseSelfAllocatedMemory() {
    for (int dmaBufFd : dmaBufFds) {
        close(dmaBufFd);
    }
    dmaBufFds.clear();
    allocatedBytes = 0;
}
