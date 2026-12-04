#include "app/run_mpp_encode.h"

#include <algorithm>
#include <filesystem>

#include "common/log.h"
#include "common/mpp_utils.h"
#include "common/process_cpu_meter.h"
#include "common/time_utils.h"
#include "encoder/mpp_encoder.h"
#include "sink/frame_stats_writer.h"
#include "sink/run_summary_writer.h"
#include "sink/stream_file_writer.h"
#include "source/yuv_file_reader.h"

static const char *const kTag = "MppEncode";
static constexpr int kDrainTryCount = 8;

static MppEncRcMode toMppRcMode(RateControlMode rcMode) {
    switch (rcMode) {
    case RateControlMode::Cbr:
        return MPP_ENC_RC_MODE_CBR;
    case RateControlMode::Vbr:
        return MPP_ENC_RC_MODE_VBR;
    case RateControlMode::Avbr:
        return MPP_ENC_RC_MODE_AVBR;
    case RateControlMode::FixQp:
        return MPP_ENC_RC_MODE_FIXQP;
    }
    return MPP_ENC_RC_MODE_CBR;
}

static EncoderConfig buildEncoderConfig(const ExperimentConfig &config) {
    EncoderConfig encoderConfig;
    encoderConfig.width = config.width;
    encoderConfig.height = config.height;
    encoderConfig.codingType = config.isHevc ? MPP_VIDEO_CodingHEVC : MPP_VIDEO_CodingAVC;
    encoderConfig.rcMode = toMppRcMode(config.rcMode);
    encoderConfig.targetBps = config.targetBps;
    encoderConfig.maxBps = config.maxBps;
    encoderConfig.minBps = config.minBps;
    encoderConfig.fps = config.fps;
    encoderConfig.gopFrameCount = config.gopFrameCount;
    encoderConfig.fixedQp = config.fixedQp;
    encoderConfig.isSmartGopEnabled = config.isSmartGopEnabled;
    encoderConfig.virtualIntraIntervalFrameCount = config.virtualIntraIntervalFrameCount;

    // 故障注入：只改交给编码器的参数，汇总里还写“以为设的”
    if (config.faultName == "bps-kbps") {
        encoderConfig.targetBps = config.targetBps / 1000;
    } else if (config.faultName == "fixqp-init-only") {
        encoderConfig.shouldSetAllFixQpKeys = false;
    } else if (config.faultName == "rc-number-2") {
        encoderConfig.rcModeNumberOverride = 2; // 枚举里 2 是 FIXQP（rk_venc_rc.h），不是 AVBR
    }
    if (!config.faultName.empty()) {
        LOGW(kTag, "故障注入：%s", config.faultName.c_str());
    }
    return encoderConfig;
}

int runMppEncode(const ExperimentConfig &config) {
    // 第 1 步 打开输入、编码器、输出
    YuvFileReader yuvReader;
    if (!yuvReader.open(config.inputPath.c_str(), config.width, config.height, config.loopCount)) {
        return 1;
    }
    MppEncoder encoder;
    if (!encoder.init(buildEncoderConfig(config))) {
        return 1;
    }
    StreamFileWriter streamWriter;
    if (!streamWriter.open(config.outputPath.c_str())) {
        return 1;
    }
    FrameStatsWriter statsWriter;
    if (!config.statsPath.empty() && !statsWriter.open(config.statsPath.c_str())) {
        return 1;
    }
    std::vector<uint8_t> header;
    if (!encoder.getHeader(header) || !streamWriter.writeBytes(header)) {
        return 1;
    }

    // 第 2 步 一块输入 buffer，每帧都读进同一块（同步编码：encode 返回时编码器已经读完了）
    const int horStride = encoder.getHorStride();
    const int verStride = encoder.getVerStride();
    MppBufferGroup rawGroup = nullptr;
    MPP_CHECK(mpp_buffer_group_get_internal(&rawGroup, MPP_BUFFER_TYPE_DRM), 1);
    MppBufferGroupPtr frameGroupPtr(rawGroup);
    MppBuffer rawBuffer = nullptr;
    MPP_CHECK(mpp_buffer_get(frameGroupPtr.get(), &rawBuffer, static_cast<size_t>(horStride) * verStride * 3 / 2), 1);
    MppBufferPtr frameBufferPtr(rawBuffer);
    uint8_t *frameAddress = static_cast<uint8_t *>(mpp_buffer_get_ptr(frameBufferPtr.get()));

    // 第 3 步 读一帧、编一帧、写一帧
    ProcessCpuMeter cpuMeter;
    cpuMeter.start();
    EncodedPacket encodedPacket;
    int encodedFrameCount = 0;
    int keyFrameCount = 0;
    int longTermRefFrameCount = 0;
    double totalEncodeMs = 0;
    double maxEncodeMs = 0;
    double qpSum = 0;
    int qpFrameCount = 0;
    while (config.maxFrameCount == 0 || encodedFrameCount < config.maxFrameCount) {
        bool isEndOfInput = false;
        if (!yuvReader.readNextFrame(frameAddress, horStride, verStride, isEndOfInput)) {
            return 1;
        }
        if (isEndOfInput) {
            break;
        }
        const double encodeStartMs = getNowMs();
        if (!encoder.encode(frameBufferPtr.get(), encodedPacket, false)) {
            return 1;
        }
        const double encodeMs = getNowMs() - encodeStartMs;
        if (!streamWriter.writeBytes(encodedPacket.data)) {
            return 1;
        }

        totalEncodeMs += encodeMs;
        maxEncodeMs = std::max(maxEncodeMs, encodeMs);
        keyFrameCount += encodedPacket.isKeyFrame ? 1 : 0;
        longTermRefFrameCount += encodedPacket.isUsingLongTermRef ? 1 : 0;
        if (encodedPacket.averageQp >= 0) {
            qpSum += encodedPacket.averageQp;
            qpFrameCount++;
        }
        if (statsWriter.isOpen()) {
            FrameStat frameStat;
            frameStat.frameIndex = encodedFrameCount;
            frameStat.sizeBytes = encodedPacket.data.size();
            frameStat.isKeyFrame = encodedPacket.isKeyFrame;
            frameStat.averageQp = encodedPacket.averageQp;
            frameStat.encodeDurationUs = static_cast<int64_t>(encodeMs * 1000);
            frameStat.isUsingLongTermRef = encodedPacket.isUsingLongTermRef;
            if (!statsWriter.writeFrameStat(frameStat)) {
                return 1;
            }
        }
        encodedFrameCount++;
    }

    // 第 4 步 排空：送 EOS，直到拿到带 EOS 标志的包
    for (int tryIndex = 0; tryIndex < kDrainTryCount; ++tryIndex) {
        if (!encoder.encode(nullptr, encodedPacket, true) || !streamWriter.writeBytes(encodedPacket.data)) {
            return 1;
        }
        if (encodedPacket.isEos) {
            break;
        }
    }
    const double wallSeconds = cpuMeter.getWallSecondsSinceStart();
    const double cpuSeconds = cpuMeter.getCpuSecondsSinceStart();

    // 第 5 步 汇总
    if (encodedFrameCount == 0) {
        LOGE(kTag, "一帧都没编");
        return 1;
    }
    RunSummary summary;
    summary.runName = config.runName;
    summary.encoderName = "mpp";
    summary.presetName = "-";
    summary.inputName = std::filesystem::path(config.inputPath).filename().string();
    summary.codecName = config.isHevc ? "h265" : "h264";
    summary.rcModeName = getRateControlModeName(config.rcMode);
    summary.targetBps = config.targetBps;
    summary.gopFrameCount = config.gopFrameCount;
    summary.fixedQp = config.rcMode == RateControlMode::FixQp ? config.fixedQp : -1;
    summary.loopCount = config.loopCount;
    summary.fps = config.fps;
    summary.frameCount = encodedFrameCount;
    summary.keyFrameCount = keyFrameCount;
    summary.totalBytes = streamWriter.getWrittenBytes();
    summary.actualBps = static_cast<double>(summary.totalBytes) * 8 * config.fps / encodedFrameCount;
    summary.averageQp = qpFrameCount > 0 ? qpSum / qpFrameCount : -1;
    summary.wallSeconds = wallSeconds;
    summary.cpuSeconds = cpuSeconds;
    summary.averageEncodeMs = totalEncodeMs / encodedFrameCount;
    summary.maxEncodeMs = maxEncodeMs;
    summary.isSmartGopEnabled = config.isSmartGopEnabled;
    summary.virtualIntraIntervalFrameCount = config.isSmartGopEnabled ? config.virtualIntraIntervalFrameCount : 0;
    if (config.isSmartGopEnabled) {
        LOGI(kTag, "smart GOP：用了长期参考帧的帧 %d 个（预期约每 %d 帧一个）", longTermRefFrameCount,
             config.virtualIntraIntervalFrameCount);
    }
    LOGI(kTag, "%s：%d 帧（I 帧 %d），%lld 字节，实际 %.0f bps（目标 %d），平均 QP %.1f，每帧 %.2f ms，CPU %.0f%%",
         config.runName.c_str(), encodedFrameCount, keyFrameCount, static_cast<long long>(summary.totalBytes),
         summary.actualBps, config.targetBps, summary.averageQp, summary.averageEncodeMs,
         wallSeconds > 0 ? cpuSeconds / wallSeconds * 100 : 0);
    if (!config.summaryPath.empty() && !appendRunSummary(config.summaryPath.c_str(), summary)) {
        return 1;
    }
    return 0;
}
