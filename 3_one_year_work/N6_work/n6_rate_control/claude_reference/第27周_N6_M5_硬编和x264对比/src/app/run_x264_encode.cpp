#include "app/run_x264_encode.h"

#include <algorithm>
#include <filesystem>
#include <vector>

#include "common/log.h"
#include "common/process_cpu_meter.h"
#include "common/time_utils.h"
#include "encoder/x264_encoder.h"
#include "sink/frame_stats_writer.h"
#include "sink/run_summary_writer.h"
#include "sink/stream_file_writer.h"
#include "source/yuv_file_reader.h"

static const char *const kTag = "X264Encode";

static X264EncoderConfig buildX264Config(const ExperimentConfig &config) {
    X264EncoderConfig x264Config;
    x264Config.codecName = config.x264CodecName;
    x264Config.width = config.width;
    x264Config.height = config.height;
    x264Config.fps = config.fps;
    x264Config.targetBps = config.targetBps;
    x264Config.gopFrameCount = config.gopFrameCount;
    x264Config.fixedQp = config.fixedQp;
    x264Config.presetName = config.presetName;
    x264Config.threadCount = config.threadCount;
    switch (config.rcMode) {
    case RateControlMode::Vbr:
        x264Config.rateControl = X264RateControl::Vbr;
        break;
    case RateControlMode::FixQp:
        x264Config.rateControl = X264RateControl::FixQp;
        break;
    case RateControlMode::Cbr:
    case RateControlMode::Avbr: // 参数解析已经拦掉了
        x264Config.rateControl = X264RateControl::Cbr;
        break;
    }
    return x264Config;
}

static RunSummary buildBaseSummary(const ExperimentConfig &config, const char *encoderName) {
    RunSummary summary;
    summary.runName = config.runName;
    summary.encoderName = encoderName;
    summary.inputName = std::filesystem::path(config.inputPath).filename().string();
    summary.codecName = "h264";
    summary.rcModeName = getRateControlModeName(config.rcMode);
    summary.targetBps = config.targetBps;
    summary.gopFrameCount = config.gopFrameCount;
    summary.fixedQp = config.rcMode == RateControlMode::FixQp ? config.fixedQp : -1;
    summary.loopCount = config.loopCount;
    summary.fps = config.fps;
    return summary;
}

int runX264Encode(const ExperimentConfig &config) {
    // 第 1 步 打开输入、编码器、输出
    YuvFileReader yuvReader;
    if (!yuvReader.open(config.inputPath.c_str(), config.width, config.height, config.loopCount)) {
        return 1;
    }
    X264Encoder encoder;
    if (!encoder.init(buildX264Config(config))) {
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

    // 第 2 步 读一帧、送一帧、把这时出来的包都写掉。x264 有延迟（lookahead、多线程），
    // 第 N 帧送进去时出来的可能是第 N-k 帧的包，所以 CSV 的帧号用包的 pts，耗时记的是“产出这个包的那次 encode 调用”
    ProcessCpuMeter cpuMeter;
    cpuMeter.start();
    std::vector<uint8_t> packedFrame;
    std::vector<X264EncodedPacket> encodedPackets;
    int sentFrameCount = 0;
    int packetCount = 0;
    int keyFrameCount = 0;
    double totalEncodeMs = 0;
    double maxEncodeMs = 0;
    double qpSum = 0;
    int qpPacketCount = 0;

    auto writePackets = [&](double encodeMs) -> bool {
        for (const X264EncodedPacket &encodedPacket : encodedPackets) {
            if (!streamWriter.writeBytes(encodedPacket.data)) {
                return false;
            }
            packetCount++;
            keyFrameCount += encodedPacket.isKeyFrame ? 1 : 0;
            if (encodedPacket.qp >= 0) {
                qpSum += encodedPacket.qp;
                qpPacketCount++;
            }
            if (statsWriter.isOpen()) {
                FrameStat frameStat;
                frameStat.frameIndex = static_cast<int>(encodedPacket.frameIndex);
                frameStat.sizeBytes = encodedPacket.data.size();
                frameStat.isKeyFrame = encodedPacket.isKeyFrame;
                frameStat.averageQp = encodedPacket.qp;
                frameStat.encodeDurationUs = static_cast<int64_t>(encodeMs * 1000);
                if (!statsWriter.writeFrameStat(frameStat)) {
                    return false;
                }
            }
        }
        encodedPackets.clear();
        return true;
    };

    while (config.maxFrameCount == 0 || sentFrameCount < config.maxFrameCount) {
        bool isEndOfInput = false;
        if (!yuvReader.readNextPackedFrame(packedFrame, isEndOfInput)) {
            return 1;
        }
        if (isEndOfInput) {
            break;
        }
        const double encodeStartMs = getNowMs();
        if (!encoder.encode(packedFrame.data(), sentFrameCount, encodedPackets)) {
            return 1;
        }
        const double encodeMs = getNowMs() - encodeStartMs;
        totalEncodeMs += encodeMs;
        maxEncodeMs = std::max(maxEncodeMs, encodeMs);
        if (!writePackets(encodeMs)) {
            return 1;
        }
        sentFrameCount++;
    }

    // 第 3 步 冲刷：送 nullptr，把压在编码器里的包全取出来
    const double flushStartMs = getNowMs();
    if (!encoder.encode(nullptr, 0, encodedPackets)) {
        return 1;
    }
    const double flushMs = getNowMs() - flushStartMs;
    totalEncodeMs += flushMs;
    if (!writePackets(flushMs)) {
        return 1;
    }
    const double wallSeconds = cpuMeter.getWallSecondsSinceStart();
    const double cpuSeconds = cpuMeter.getCpuSecondsSinceStart();

    // 第 4 步 汇总。每帧平均耗时 = 所有 encode 调用（含冲刷）的总时间 ÷ 帧数，多线程时它反映吞吐，不是单帧延迟
    if (sentFrameCount == 0 || packetCount != sentFrameCount) {
        LOGE(kTag, "送了 %d 帧，出来 %d 个包，对不上", sentFrameCount, packetCount);
        return 1;
    }
    RunSummary summary = buildBaseSummary(config, "x264");
    summary.presetName = config.presetName;
    summary.frameCount = sentFrameCount;
    summary.keyFrameCount = keyFrameCount;
    summary.totalBytes = streamWriter.getWrittenBytes();
    summary.actualBps = static_cast<double>(summary.totalBytes) * 8 * config.fps / sentFrameCount;
    summary.averageQp = qpPacketCount > 0 ? qpSum / qpPacketCount : -1;
    summary.wallSeconds = wallSeconds;
    summary.cpuSeconds = cpuSeconds;
    summary.averageEncodeMs = totalEncodeMs / sentFrameCount;
    summary.maxEncodeMs = maxEncodeMs;
    LOGI(kTag, "%s：%d 帧（I 帧 %d），%lld 字节，实际 %.0f bps（目标 %d），平均 QP %.1f，%.1f fps，CPU %.0f%%",
         config.runName.c_str(), sentFrameCount, keyFrameCount, static_cast<long long>(summary.totalBytes),
         summary.actualBps, config.targetBps, summary.averageQp, sentFrameCount / wallSeconds,
         wallSeconds > 0 ? cpuSeconds / wallSeconds * 100 : 0);
    if (!config.summaryPath.empty() && !appendRunSummary(config.summaryPath.c_str(), summary)) {
        return 1;
    }
    return 0;
}

int runReadOnlyBaseline(const ExperimentConfig &config) {
    YuvFileReader yuvReader;
    if (!yuvReader.open(config.inputPath.c_str(), config.width, config.height, config.loopCount)) {
        return 1;
    }
    // 拷到一块按 16 对齐 stride 的内存里，模拟“读进编码器的输入 buffer”
    const int horStride = (config.width + 15) / 16 * 16;
    const int verStride = (config.height + 15) / 16 * 16;
    std::vector<uint8_t> strideFrame(static_cast<size_t>(horStride) * verStride * 3 / 2);

    ProcessCpuMeter cpuMeter;
    cpuMeter.start();
    int readFrameCount = 0;
    while (config.maxFrameCount == 0 || readFrameCount < config.maxFrameCount) {
        bool isEndOfInput = false;
        if (!yuvReader.readNextFrame(strideFrame.data(), horStride, verStride, isEndOfInput)) {
            return 1;
        }
        if (isEndOfInput) {
            break;
        }
        readFrameCount++;
    }
    RunSummary summary = buildBaseSummary(config, "none");
    summary.rcModeName = "-";
    summary.frameCount = readFrameCount;
    summary.wallSeconds = cpuMeter.getWallSecondsSinceStart();
    summary.cpuSeconds = cpuMeter.getCpuSecondsSinceStart();
    LOGI(kTag, "只读不编：%d 帧，%.2f 秒，CPU %.2f 秒（%.0f%%）", readFrameCount, summary.wallSeconds, summary.cpuSeconds,
         summary.wallSeconds > 0 ? summary.cpuSeconds / summary.wallSeconds * 100 : 0);
    if (!config.summaryPath.empty() && !appendRunSummary(config.summaryPath.c_str(), summary)) {
        return 1;
    }
    return 0;
}
