// 复制自 3_one_year_work/N0_work/n0_nvr_mosaic/claude_reference/第02周_N0_M4和M5上板/src/encoder/mpp_encoder.h
// 改动：EncoderConfig 加 maxBps / minBps / fixedQp，bps → targetBps，gop → gopFrameCount；包里带平均 QP
// 第 26 周：加 smart GOP（isSmartGopEnabled、virtualIntraIntervalFrameCount），包里带“用了长期参考帧”标志
#pragma once

#include <cstdint>
#include <rockchip/rk_mpi.h>
#include <vector>

struct EncoderConfig {
    int width = 1920;
    int height = 1080;
    int horStride = 0; // 0 = ALIGN(width, 16)
    int verStride = 0; // 0 = ALIGN(height, 16)
    MppCodingType codingType = MPP_VIDEO_CodingAVC;
    MppEncRcMode rcMode = MPP_ENC_RC_MODE_CBR;
    int targetBps = 4 * 1000 * 1000; // rc:bps_target
    int maxBps = 0;                  // rc:bps_max，0 = 按 mpi_enc_test.c 的默认比例（target × 17/16）
    int minBps = 0;                  // rc:bps_min，0 = CBR target × 15/16，VBR / AVBR target × 1/16
    int fps = 30;
    int gopFrameCount = 60; // rc:gop
    int fixedQp = 28;       // 只在 FIXQP 时用：qp_init / min / max / min_i / max_i / fqp_* 都设成它
    bool isSmartGopEnabled = false;         // true = 用 buildSmartGopRefCfg 设 rc:ref_cfg
    int virtualIntraIntervalFrameCount = 0; // 虚拟 I 帧间隔（mpi_enc_test 的 vi_len）

    // 下面两个只给故障注入用（第 27 周），正常都不改
    bool shouldSetAllFixQpKeys = true; // false = FIXQP 只设 rc:qp_init
    int rcModeNumberOverride = -1;     // >= 0：rc:mode 直接写这个数字，其余按 rcMode 设
};

struct EncodedPacket {
    std::vector<uint8_t> data;
    bool isKeyFrame = false;
    bool isEos = false;
    int averageQp = -1; // 包 meta 里的 KEY_ENC_AVERAGE_QP；没有就是 -1
    bool isUsingLongTermRef = false; // 包 meta 里有 KEY_ENC_USE_LTR：smart GOP 下就是虚拟 I 帧（mpi_enc_test.c 打印 "vi"）
};

class MppEncoder {
public:
    MppEncoder() = default;
    MppEncoder(const MppEncoder &) = delete;
    MppEncoder &operator=(const MppEncoder &) = delete;
    ~MppEncoder();

    bool init(const EncoderConfig &requestedConfig);
    bool getHeader(std::vector<uint8_t> &header);
    bool encode(MppBuffer frameBuffer, EncodedPacket &encodedPacket, bool isInputEos);

    int getHorStride() const { return horStride; }
    int getVerStride() const { return verStride; }

private:
    bool setRateControlCfg();

    MppCtx encoderCtx = nullptr;
    MppApi *encoderApi = nullptr;
    MppEncCfg encoderCfg = nullptr;
    EncoderConfig config;
    int horStride = 0;
    int verStride = 0;
};
