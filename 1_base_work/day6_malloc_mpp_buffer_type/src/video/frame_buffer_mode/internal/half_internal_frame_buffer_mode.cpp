#include "video/frame_buffer_mode/internal/half_internal_frame_buffer_mode.h"

/**
 * @brief 短名字
 * @return "半内部分配"
 * @note 无
 */
const char *HalfInternalFrameBufferMode::getTitle() const {
    return "半内部分配";
}

/**
 * @brief 说明
 * @return 说明文字
 * @note 无
 */
const char *HalfInternalFrameBufferMode::getDescription() const {
    return "我们按 buf_size 建一个内部组（MPP 分配内存），用 limit_config 限制最多 24 块，"
           "再通过 SET_EXT_BUF_GROUP 交给解码器。mpi_dec_test 默认用这种。";
}

/**
 * @brief 命令行名字
 * @return "half-internal"
 * @note 无
 */
const char *HalfInternalFrameBufferMode::getCommandLineName() const {
    return "half-internal";
}

/**
 * @brief 谁分配
 * @return 说明文字
 * @note 见 createGroup 的说明
 */
std::string HalfInternalFrameBufferMode::getAllocatorName() const {
    return "MPP 内部组（请求 DRM，有 dma-heap 时实际用 system-uncached；我们建组、限块数）";
}

/**
 * @brief 块数上限
 * @return 24
 * @note 文档说这个上限"不是 100% 准确"
 */
int HalfInternalFrameBufferMode::getGroupLimitCount() const {
    return kFrameBufferCount;
}

/**
 * @brief 建一个内部组
 * @param[out] outputGroup  建好的组
 * @return true = 成功
 * @note mpp_buffer_group_get_internal(&组, 类型)：“内部”组 = 组里的内存由 MPP 分配。
 *       类型写的是 DRM，但这只是“请求”：MPP 选分配器时，板子上有 /dev/dma_heap 就优先用 dma-heap
 *       （mpp_allocator.cpp 第 170～171 行），没带 CACHABLE 标志 → 用 system-uncached 这个 heap
 *       （allocator_dma_heap.c 第 77 行 heap_infos[0]）。不管实际是哪种，每块都有 dma-buf fd，RGA 能用
 */
bool HalfInternalFrameBufferMode::createGroup(MppBufferGroup &outputGroup) {
    MPP_CHECK(mpp_buffer_group_get_internal(&outputGroup, MPP_BUFFER_TYPE_DRM), false);
    return true;
}

/**
 * @brief 准备组里的内存：只定上限，不分配
 * @param[in] frameGroup       内部组
 * @param[in] bufferSizeBytes  每块最大字节数
 * @return true = 成功
 * @note mpp_buffer_group_limit_config(组, 每块最大字节数, 最多几块)：组里 buffer 用光时，解码器停下来等我们还回 buffer，
 *       不会无限分配。MPP 是按需分配的：块数会慢慢涨到上限，不是一开始就分配满
 */
bool HalfInternalFrameBufferMode::setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) {
    MPP_CHECK(mpp_buffer_group_limit_config(frameGroup, bufferSizeBytes, kFrameBufferCount), false);
    return true;
}
