#pragma once

#include "video/frame_buffer_mode/frame_buffer_mode.h"

/**
 * @brief 配置 2 半内部分配（《MPP 开发参考》3.3.2 模式二，mpi_dec_test 默认）：我们建内部组、定块数上限，内存由 MPP 分配
 * @note 和其他 3 种的差别：createGroup 建“内部”组（mpp_buffer_group_get_internal）；
 *       setUpGroupMemory 只调 limit_config 定上限，不分配——MPP 在解码器要 buffer 时按需分配
 */
class HalfInternalFrameBufferMode : public FrameBufferMode {
public:
    FrameBufferModeKind getKind() const override { return FrameBufferModeKind::HalfInternal; }
    const char *getTitle() const override;
    const char *getDescription() const override;
    const char *getCommandLineName() const override;
    std::string getAllocatorName() const override;
    int getGroupLimitCount() const override;

protected:
    bool createGroup(MppBufferGroup &outputGroup) override;
    bool setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) override;
};
