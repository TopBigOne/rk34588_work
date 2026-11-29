//
// Created by DEV on 2026/11/27.
//
#pragma once
#include "common/mpp_utils.h"
#include <cstddef>
#include <cstdint>
#include <rockchip/rk_mpi.h>
#include <string>

enum class FeedResult {
    Sent,
    Full,
    Error,
};

enum class GetFrameResult { Frame, None, Error };

class MppDecoder {
public:
    MppDecoder() = default;
    /**
     * @brief 销毁解码器（mpp_destroy），释放配置
     * @return 无
     * @note 成员 frameGroupPtr 在析构函数体执行完以后才析构，所以 buffer 组比 MppCtx 晚释放
     */
    ~MppDecoder();
    MppDecoder(const MppDecoder&)            = delete;
    MppDecoder& operator=(const MppDecoder&) = delete;

    bool init(MppCodingType codingType, const char* requestLogName);

    FeedResult feed(const uint8_t* data, size_t sizeBytes, bool isEos);
    GetFrameResult getFrame(MppFramePtr& outputFramePtr);

    int getInfoChangeCount() const {
        return infoChangeCount;
    }


private:
    bool handleInfoChange(MppFrame infoChangeFrame);
    std::string logName;
    MppBufferGroupPtr bufferGroupPtr;
    MppCtx decoderCtx                      = nullptr;
    MppApi* decoderApi                     = nullptr;
    MppDecCfg decoderCfg                   = nullptr;
    int infoChangeCount                    = 0;
    static constexpr int kFrameBufferCount = 24;
};
