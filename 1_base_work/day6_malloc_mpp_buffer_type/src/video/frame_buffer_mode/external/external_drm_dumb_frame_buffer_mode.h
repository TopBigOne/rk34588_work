#pragma once

#include <string>

#include "video/frame_buffer_mode/external/external_frame_buffer_mode.h"

/**
 * @brief 配置 4 纯外部分配 —— DRM dumb：我们从 /dev/dri/card0 分配 dumb buffer，PRIME 导出成 dma-buf fd，commit 进外部组
 * @note 和配置 3 的差别只有两步：打开 /dev/dri/card0；分配一块要三次 ioctl（CREATE_DUMB → PRIME_HANDLE_TO_FD → DESTROY_DUMB）
 */
class ExternalDrmDumbFrameBufferMode : public ExternalFrameBufferMode {
public:
    /**
     * @brief 析构：close DRM 设备 fd
     * @return 无
     * @note 先于父类析构运行；dma-buf 导出后不依赖 DRM fd，先关没关系
     */
    ~ExternalDrmDumbFrameBufferMode() override;

    FrameBufferModeKind getKind() const override { return FrameBufferModeKind::ExternalDrmDumb; }
    const char *getTitle() const override;
    const char *getDescription() const override;
    const char *getCommandLineName() const override;
    std::string getAllocatorName() const override;

protected:
    bool openAllocatorDeviceIfNeeded() override;
    bool allocOneDmaBuf(size_t bufferSizeBytes, int &outputDmaBufFd, size_t &outputSizeBytes) override;

private:
    int drmCardFd = -1; // 打开的 /dev/dri/card0；-1 = 还没打开

    static constexpr const char *kDrmCardPath = "/dev/dri/card0";
};
