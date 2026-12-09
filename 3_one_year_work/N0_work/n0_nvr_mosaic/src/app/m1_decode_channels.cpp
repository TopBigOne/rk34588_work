//
// Created by DEV on 2026/11/26.
//

#include "m1_decode_channels.h"

#include "app/app_config.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_stage.h"
#include <memory>
#include <string>
#include <thread>
#include <utility> // just for std:move
#include <vector>

static const char* const kTag = "M1";
struct ChannelDecodeResult {
    bool isDecodeOk  = false;
    double elapsedMs = 0;
};


static void runDecodeThread(DecodeStage& decodeStage, ChannelDecodeResult& result) {
    const double startMs = getNowMs();
    while (true) {
        MppFramePtr framePtr;
        DecodeFrameResult decodeFrameResult = decodeStage.decodeNextFrame(framePtr);
        if (decodeFrameResult == DecodeFrameResult::EndOfStream) {
            result.isDecodeOk = true;
            break;
        }
        if (decodeFrameResult == DecodeFrameResult::Error) {
            result.isDecodeOk = false;
            break;
        }
    }
    result.elapsedMs = getNowMs() - startMs;
}

/**
 * M1: 4路解码同时跑
 * @return
 */
int runM1DecodeChannels() {
    // step 1:
    std::vector<std::unique_ptr<DecodeStage>> decodeStagePtrs;
    for (int i = 0; i < kChannelCount; ++i) {
        std::string logName = "ch" + std::to_string(i);
        auto decodeStage    = std::make_unique<DecodeStage>();
        if (!decodeStage->open(kChannelInputs[i].streamPath, kChannelInputs[i].codingType, logName.c_str())) {
            return 1;
        }
        decodeStagePtrs.push_back(std::move(decodeStage));
    }
    // step 2: 每路起一个线程
    std::vector<ChannelDecodeResult> results(kChannelCount);
    std::vector<std::thread> decodeThreads;
    const double startMs = getNowMs();
    for (int i = 0; i < kChannelCount; ++i) {
        DecodeStage& decodeStage    = *decodeStagePtrs[i];
        ChannelDecodeResult& result = results[i];
        decodeThreads.emplace_back([&decodeStage, &result] { runDecodeThread(decodeStage, result); });
    }

    // step 3: 等解码线程运行完再退出
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;

    // step 4: print result
    bool isAllOk = true;
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        const DecodeStage& decodeStage    = *decodeStagePtrs[channelIndex];
        const ChannelDecodeResult& result = results[channelIndex];
        LOGI(kTag, "ch%d %s：%s，正常帧 %d，错误帧 %d，读入 %lld 字节，用时 %.0f ms",
            channelIndex,
            kChannelInputs[channelIndex].streamPath,
            result.isDecodeOk ? "解完" : "出错",
            decodeStage.getDecodedFrameCount(),
            decodeStage.getErrorFrameCount(),
            static_cast<long long>(decodeStage.getReadBytes()),
            result.elapsedMs);

        if (!result.isDecodeOk || decodeStage.getErrorFrameCount() > 0) {
            isAllOk = false;
        }
    }
    LOGI(kTag, "4 路全部结束，总用时 %.0f ms", elapsedMs);
    return isAllOk ? 0 : 1;
}
