#include "video/frame_buffer_mode/internal/pure_internal_frame_buffer_mode.h"

/**
 * @brief 短名字
 * @return "纯内部分配"
 * @note 无
 */
const char *PureInternalFrameBufferMode::getTitle() const {
    return "纯内部分配";
}

/**
 * @brief 说明
 * @return 说明文字
 * @note 无
 */
const char *PureInternalFrameBufferMode::getDescription() const {
    return "不给解码器 buffer 组，info change 时只回一句 INFO_CHANGE_READY。"
           "组和内存都由解码器自己建、自己分配。最简单，但用多少内存控制不了。";
}

/**
 * @brief 命令行名字
 * @return "pure-internal"
 * @note 无
 */
const char *PureInternalFrameBufferMode::getCommandLineName() const {
    return "pure-internal";
}

/**
 * @brief 谁分配
 * @return 说明文字
 * @note 类型 ION 只是请求：板子上有 /dev/dma_heap 时 MPP 实际用 dma-heap，带 CACHABLE → system 这个 heap（带 CPU 缓存）
 *       （mpp_allocator.cpp 第 161～162 行、allocator_dma_heap.c 第 79 行）
 */
std::string PureInternalFrameBufferMode::getAllocatorName() const {
    return "MPP 解码器自己建的内部组（请求 ION|CACHABLE，有 dma-heap 时实际用 system）";
}

/**
 * @brief 块数上限
 * @return 0：不知道，解码器自己定
 * @note 实际用了几块看统计里的“输出帧见过的不同 buffer”
 */
int PureInternalFrameBufferMode::getGroupLimitCount() const {
    return 0;
}

/**
 * @brief 建组：不建
 * @param[out] outputGroup  写 nullptr
 * @return true
 * @note 父类看到组是空的，就不会调 MPP_DEC_SET_EXT_BUF_GROUP；
 *       解码器发现自己没有组，打印 "mpp_dec use internal frame buffer group" 并自己建一个
 */
bool PureInternalFrameBufferMode::createGroup(MppBufferGroup &outputGroup) {
    outputGroup = nullptr;
    return true;
}

/**
 * @brief 准备组里的内存：什么都不做
 * @param[in] frameGroup       nullptr
 * @param[in] bufferSizeBytes  不用
 * @return true
 * @note 解码器自己的组没有块数上限，要输出 buffer 时组里没有空闲的就新分配一块
 */
bool PureInternalFrameBufferMode::setUpGroupMemory(MppBufferGroup /*frameGroup*/, size_t /*bufferSizeBytes*/) {
    return true;
}
