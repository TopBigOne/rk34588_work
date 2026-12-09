//
// Created by DEV on 2026/11/26.
//

#include "app/m3_encode_mosaic.h"

#include "app/app_config.h"
#include "app/channel_helpers.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_channel.h"
#include "pipeline/encode/encode_stage.h"
#include "pipeline/mosaic_compose_stage.h"
#include <memory>
#include <thread>
#include <vector>

/**
 * @brief 拼图编码循环：拼一张、编一张，直到所有路都结束，最后排空编码器
 * @param[in,out] channelPtrs   各路通道（解码线程已经在跑）
 * @param[in,out] composeStage  拼图段
 * @param[in,out] encodeStage   编码段
 * @return true = 正常结束；false = 拼图或编码出错（已经叫停所有通道）
 * @note 大图 buffer 只有一块：encodePicture 返回时编码器已经读完，下一次 compose 才能改它
 */
static bool runComposeEncodeLoop(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    MosaicComposeStage& composeStage, EncodeStage& encodeStage) {
    while (true) {
        const ComposeResult composeResult = composeStage.composeNextMosaic(channelPtrs);
        if (composeResult == ComposeResult::AllChannelsEnded) {
            return encodeStage.drainEncoder();
        }
        if (composeResult != ComposeResult::Mosaic) {
            abortAllChannels(channelPtrs);
            return false;
        }
        if (!encodeStage.encodePicture(composeStage.getMosaicPicture())) {
            abortAllChannels(channelPtrs);
            return false;
        }
    }
}

/**
 * @brief 4 路解码 → 拼图 → 编码，写进 outputPath
 * @param[in] outputPath  输出路径
 * @param[in] tag         日志标签
 * @return 0 = 成功；1 = 失败
 * @note 第 1 步 打开 4 路；第 2 步 打开拼图段；第 3 步 打开编码段；第 4 步 起解码线程；
 *       第 5 步 主线程拼图编码；第 6 步 等解码线程结束；第 7 步 打印结果
 */
int runMosaicEncodePipeline(const char* outputPath, const char* tag) {
    // 第 1 步 打开 4 路通道
    std::vector<std::unique_ptr<DecodeChannel>> channelPtrs;
    if (!openAllChannels(channelPtrs)) {
        return 1;
    }

    // 第 2 步 打开拼图段
    MosaicComposeStage composeStage;
    if (!composeStage.open(kMosaicWidth, kMosaicHeight, kMosaicColumnCount, kMosaicRowCount, kChannelCount)) {
        return 1;
    }

    // 第 3 步 打开编码段。编码器的 stride 必须和大图 buffer 的实际排布一样（1920x1088），直接从大图取
    // 这里只读 width、height、horStride、verStride 这 4 个"排布"字段，不读像素（还一张都没拼）。
    // 它们只在 composeStage.open() 里赋值（mosaic_compose_stage.cpp:46-47），open 失败上面已经 return；
    // 之后谁也改不了：getMosaicPicture() 返回 const&，resizeNv12IntoRectByRga 的参数也是 const&，
    // 所以这里读到的值 = 以后每次 encodePicture 时大图 buffer 的实际排布。
    // 像素对不对由拼图循环保证：RGA 失败时 composeNextMosaic 返回 Error，runComposeEncodeLoop 直接叫停，
    // 拼了一半的大图走不到 encodePicture（见 doc/img/m2/rga_paste_into_cell.svg）
    const Nv12Picture& mosaicPicture = composeStage.getMosaicPicture();
    EncoderConfig encoderConfig;
    encoderConfig.width      = mosaicPicture.width;
    encoderConfig.height     = mosaicPicture.height;
    encoderConfig.horStride  = mosaicPicture.horStride;
    encoderConfig.verStride  = mosaicPicture.verStride;
    encoderConfig.codingType = MPP_VIDEO_CodingHEVC;
    encoderConfig.rcMode     = MPP_ENC_RC_MODE_CBR;
    encoderConfig.bps        = kMosaicBps;
    encoderConfig.fps        = kMosaicFps;
    encoderConfig.gop        = kMosaicGop;
    EncodeStage encodeStage;
    if (!encodeStage.open(encoderConfig, outputPath)) { // outputPath 是 FIFO 时，在这里等 gst 打开读端
        return 1;
    }

    // 第 4 步 每路起一个解码线程（为什么先取出 DecodeChannel&，见 m2_compose_mosaic.cpp 第 3 步）
    const double startMs = getNowMs();
    std::vector<std::thread> decodeThreads;
    for (std::unique_ptr<DecodeChannel>& channelPtr : channelPtrs) {
        DecodeChannel& channel = *channelPtr;
        decodeThreads.emplace_back([&channel] { channel.runDecodeLoop(); });
    }

    // 第 5 步 主线程拼图、编码
    const bool isComposeEncodeOk = runComposeEncodeLoop(channelPtrs, composeStage, encodeStage);

    // 第 6 步 等解码线程结束
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;

    // 第 7 步 打印结果
    const bool isChannelsOk     = checkAndPrintChannelResults(channelPtrs, composeStage, tag);
    const int encodedFrameCount = encodeStage.getEncodedFrameCount();
    LOGI(tag, "拼了 %d 张大图，编码 %d 帧，用时 %.0f ms，%.1f fps", composeStage.getComposedMosaicCount(),
        encodedFrameCount, elapsedMs, elapsedMs > 0 ? encodedFrameCount * 1000.0 / elapsedMs : 0.0);
    LOGI(tag, "输出 %lld 字节（%s）", static_cast<long long>(encodeStage.getWrittenBytes()), outputPath);
    if (!isComposeEncodeOk || !isChannelsOk) {
        LOGE(tag, "失败：拼图编码%s，通道%s", isComposeEncodeOk ? "正常" : "出错", isChannelsOk ? "正常" : "不正常");
        return 1;
    }
    return 0;
}

/**
 * @brief M3：拼图编码，输出到文件
 * @return 0 = 成功；1 = 失败
 * @note 和 M4 是同一条流水线，只是输出路径不同
 */
int runM3EncodeMosaic() {
    return runMosaicEncodePipeline(kM3OutputPath, "M3");
}
