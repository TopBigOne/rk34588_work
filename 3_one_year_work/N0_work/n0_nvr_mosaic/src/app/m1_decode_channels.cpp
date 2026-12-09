//
// Created by DEV on 2026/11/26.
//

#include "app/m1_decode_channels.h"

#include "app/app_config.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "pipeline/decode_stage.h"
#include <memory>
#include <string>
#include <thread>
#include <utility> // std::move
#include <vector>

static const char* const kTag = "M1";

/** 一路解码线程的结果，线程结束后主线程读 */
struct ChannelDecodeResult {
    bool isDecodeEndedOk = false; // true = 码流解完了；false = 出错
    double elapsedMs     = 0; // 这一路从开始到结束用了多少毫秒
};

/**
 * @brief 一路的解码线程：一帧一帧解到码流结束或出错，解出的帧不用、马上释放
 * @param[in,out] decodeStage    这一路的解码段（已经 open）
 * @param[out]    channelResult  这一路的结果
 * @return 无
 * @note decodedFramePtr 每圈结束时析构，帧的 buffer 马上还给解码器的内存池，所以解码不会因为内存池用完而停下
 */
static void decodeChannelToEnd(DecodeStage& decodeStage, ChannelDecodeResult& channelResult) {
    const double startMs = getNowMs();
    while (true) {
        MppFramePtr decodedFramePtr;
        const DecodeFrameResult decodeFrameResult = decodeStage.decodeNextFrame(decodedFramePtr);
        if (decodeFrameResult == DecodeFrameResult::EndOfStream) {
            channelResult.isDecodeEndedOk = true;
            break;
        }
        if (decodeFrameResult == DecodeFrameResult::Error) {
            channelResult.isDecodeEndedOk = false;
            break;
        }
    }
    channelResult.elapsedMs = getNowMs() - startMs;
}

/**
 * @brief M1：4 路同时解码
 * @return 0 = 都正常；1 = 有一路不正常
 * @note 第 1 步 打开 4 路；第 2 步 每路起一个线程；第 3 步 等线程结束；第 4 步 打印结果
 */
int runM1DecodeChannels() {
    // 第 1 步 打开 4 路。DecodeStage 放在 unique_ptr 里：它不能拷贝，vector 扩容搬元素时只能搬指针
    std::vector<std::unique_ptr<DecodeStage>> decodeStagePtrs;
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        const std::string logName = "ch" + std::to_string(channelIndex);
        auto decodeStagePtr       = std::make_unique<DecodeStage>();
        if (!decodeStagePtr->open(
                kChannelInputs[channelIndex].streamPath, kChannelInputs[channelIndex].codingType, logName.c_str())) {
            return 1;
        }
        decodeStagePtrs.push_back(std::move(decodeStagePtr));
    }

    // 第 2 步 每路起一个线程。
    // channelResults 先按路数建好再起线程：线程里拿的是元素的引用，起线程以后 vector 不能再扩容（扩容会搬家，引用就失效了）。
    // lambda 的 [&decodeStage, &channelResult]：按引用捕获，线程里用的就是这两个对象本身，不是拷贝
    std::vector<ChannelDecodeResult> channelResults(kChannelCount);
    std::vector<std::thread> decodeThreads;
    const double startMs = getNowMs();
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        DecodeStage& decodeStage           = *decodeStagePtrs[channelIndex];
        ChannelDecodeResult& channelResult = channelResults[channelIndex];
        // emplace_back(可调用对象)：直接在 vector 里构造一个 std::thread，线程马上开始跑
        decodeThreads.emplace_back([&decodeStage, &channelResult] { decodeChannelToEnd(decodeStage, channelResult); });
    }

    // 第 3 步 等所有解码线程结束。join：阻塞到那个线程跑完。不 join 就销毁 std::thread，程序会直接 terminate
    for (std::thread& decodeThread : decodeThreads) {
        decodeThread.join();
    }
    const double elapsedMs = getNowMs() - startMs;

    // 第 4 步 打印每一路的结果
    bool isAllOk = true;
    for (int channelIndex = 0; channelIndex < kChannelCount; ++channelIndex) {
        const DecodeStage& decodeStage           = *decodeStagePtrs[channelIndex];
        const ChannelDecodeResult& channelResult = channelResults[channelIndex];
        LOGI(kTag, "ch%d %s：%s，正常帧 %d，错误帧 %d，读入 %lld 字节，用时 %.0f ms", channelIndex,
            kChannelInputs[channelIndex].streamPath, channelResult.isDecodeEndedOk ? "解完" : "出错",
            decodeStage.getDecodedFrameCount(), decodeStage.getErrorFrameCount(),
            static_cast<long long>(decodeStage.getReadBytes()), channelResult.elapsedMs);

        if (!channelResult.isDecodeEndedOk || decodeStage.getErrorFrameCount() > 0) {
            isAllOk = false;
        }
    }
    LOGI(kTag, "4 路全部结束，总用时 %.0f ms", elapsedMs);
    return isAllOk ? 0 : 1;
}
