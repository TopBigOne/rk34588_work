#include "video/frame_buffer_mode/frame_buffer_mode.h"

#include <cstring> // strcmp

#include "common/log.h"
#include "video/frame_buffer_mode/external/external_dma_heap_frame_buffer_mode.h"
#include "video/frame_buffer_mode/external/external_drm_dumb_frame_buffer_mode.h"
#include "video/frame_buffer_mode/internal/half_internal_frame_buffer_mode.h"
#include "video/frame_buffer_mode/internal/pure_internal_frame_buffer_mode.h"

// 匿名命名空间：里面的东西只在本文件里能用（作用和以前在前面加 static 一样）
namespace {
    const char *const kTag = "FrameBufferMode";
} // namespace

/**
 * @brief info change 时准备内存（模板方法：顺序在这里定死，每一步“具体怎么做”交给子类）
 * @param[in] decoderCtx       解码器实例
 * @param[in] decoderApi       函数表
 * @param[in] bufferSizeBytes  一帧多大
 * @return true = 成功；false = 失败
 * @note 5 步见下面。第 1、2 步只有分辨率中途变了（第二次 info change）才真正做事
 */
bool FrameBufferMode::setUpFrameBuffers(MppCtx decoderCtx, MppApi *decoderApi, size_t bufferSizeBytes) {
    LOGI(kTag, "%s：准备输出图像内存，每块 %zu 字节", getTitle(), bufferSizeBytes);

    // 第 1 步 上次的组还在（分辨率变了）：mpp_buffer_group_clear 把组里旧大小的 buffer 全部放掉，组本身留着接着用。
    //   clear 以后 MPP 不再引用这些 buffer：内部组的内存由 MPP 回收；外部组只是删掉登记，fd 还在我们手里
    if (frameGroupPtr) {
        MPP_CHECK(mpp_buffer_group_clear(frameGroupPtr.get()), false);
    }

    // 第 2 步 放掉我们自己上次分配的内存（只有外部配置有）。必须在第 1 步之后：MPP 已经不引用旧 fd 了
    releaseSelfAllocatedMemory();

    // 第 3 步 第一次时建组。建哪种组由子类决定：纯内部不建、半内部建内部组、外部建外部组
    if (!frameGroupPtr) {
        MppBufferGroup rawFrameGroup = nullptr;
        if (!createGroup(rawFrameGroup)) {
            return false;
        }
        frameGroupPtr.reset(rawFrameGroup); // 纯内部是 nullptr，reset(nullptr) 等于什么都不拿
    }

    // 第 4 步 准备组里的内存。由子类决定：纯内部什么都不做、半内部定上限、外部自己分配再 commit
    if (!setUpGroupMemory(frameGroupPtr.get(), bufferSizeBytes)) {
        return false;
    }

    // 第 5 步 有组就交给解码器：MPP_DEC_SET_EXT_BUF_GROUP 以后，解码器要输出 buffer 就从这个组里拿。
    //   没有组（纯内部）就不交：解码器发现 mFrameGroup 是空的，会自己建一个内部组（mpp_dec_normal.cpp 第 574～577 行）
    if (frameGroupPtr) {
        MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_EXT_BUF_GROUP, frameGroupPtr.get()), false);
    }
    return true;
}

/**
 * @brief 放掉组，再放掉我们自己分配的内存
 * @return 无
 * @note 第 1 步 put 组：外部组只是删掉登记（ext_dma 分配器只 munmap，不 close fd，allocator_ext_dma.c 第 123 行）；
 *       第 2 步 子类放掉自己的内存（外部配置在这里 close fd）。顺序反了的话，MPP 组里还登记着已经关掉的 fd
 */
void FrameBufferMode::releaseFrameBuffers() {
    frameGroupPtr.reset();
    releaseSelfAllocatedMemory();
}

/**
 * @brief 编号 → 子类对象
 * @param[in] kind  编号
 * @return 新对象
 * @note switch 覆盖所有编号；最后的 return 只是让编译器不报"没有返回值"
 */
std::unique_ptr<FrameBufferMode> createFrameBufferMode(FrameBufferModeKind kind) {
    switch (kind) {
    case FrameBufferModeKind::PureInternal:
        return std::make_unique<PureInternalFrameBufferMode>();
    case FrameBufferModeKind::HalfInternal:
        return std::make_unique<HalfInternalFrameBufferMode>();
    case FrameBufferModeKind::ExternalDmaHeap:
        return std::make_unique<ExternalDmaHeapFrameBufferMode>();
    case FrameBufferModeKind::ExternalDrmDumb:
        return std::make_unique<ExternalDrmDumbFrameBufferMode>();
    }
    return std::make_unique<HalfInternalFrameBufferMode>();
}

/**
 * @brief 短名字
 * @param[in] kind  编号
 * @return 名字
 * @note 返回的是子类里的字符串常量，临时对象销毁后仍然有效
 */
const char *getFrameBufferModeTitle(FrameBufferModeKind kind) {
    return createFrameBufferMode(kind)->getTitle();
}

/**
 * @brief 说明
 * @param[in] kind  编号
 * @return 说明
 * @note 同上
 */
const char *getFrameBufferModeDescription(FrameBufferModeKind kind) {
    return createFrameBufferMode(kind)->getDescription();
}

/**
 * @brief 命令行名字 → 编号
 * @param[in]  commandLineName  名字
 * @param[out] outputKind       编号
 * @return true = 认识
 * @note 逐个比较 4 个子类的 getCommandLineName
 */
bool parseFrameBufferModeName(const char *commandLineName, FrameBufferModeKind &outputKind) {
    for (FrameBufferModeKind kind : kAllFrameBufferModeKinds) {
        if (strcmp(commandLineName, createFrameBufferMode(kind)->getCommandLineName()) == 0) {
            outputKind = kind;
            return true;
        }
    }
    return false;
}
