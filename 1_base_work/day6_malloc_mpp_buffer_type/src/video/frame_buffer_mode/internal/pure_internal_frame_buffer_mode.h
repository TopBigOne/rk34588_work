#pragma once

#include "video/frame_buffer_mode/frame_buffer_mode.h"

/**
 * @brief 配置 1 纯内部分配（《MPP 开发参考》3.3.2 模式一）：不建组、不给内存，全交给解码器
 * @note 和其他 3 种的差别：createGroup 不建组 → 父类第 5 步不调 SET_EXT_BUF_GROUP →
 *       解码器自己建内部组（请求 ION | CACHABLE，mpp_dec_normal.cpp 第 574～577 行），用多少分配多少
 */
class PureInternalFrameBufferMode : public FrameBufferMode {
public:
    FrameBufferModeKind getKind() const override { return FrameBufferModeKind::PureInternal; }
    const char *getTitle() const override;
    const char *getDescription() const override;
    const char *getCommandLineName() const override;
    std::string getAllocatorName() const override;
    int getGroupLimitCount() const override;

protected:
    bool createGroup(MppBufferGroup &outputGroup) override;
    bool setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) override;
};
