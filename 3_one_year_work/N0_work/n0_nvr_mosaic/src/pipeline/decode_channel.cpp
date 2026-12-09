//
// Created by DEV on 2026/12/4.
//
#include "pipeline/decode_channel.h"

#include "common/log.h"
#include <pthread.h>
#include <set>
#include <sys/syscall.h> // SYS_gettid：gettid 系统调用的编号
#include <unistd.h> // usleep
#include <unistd.h> // syscall
#include <utility> // std::move

static const char* const kTag = "DecodeChannel";
/**
 * @brief 构造一路通道
 * @param[in] requestedChannelIndex             第几路
 * @param[in] requestedQueueCapacityFrameCount  帧队列最多排几帧
 * @note 成员初始化列表（冒号后面那串）：在构造函数体执行之前就给成员赋初值。
 *       channelIndex 是 const、frameQueue 没有默认构造函数，这两个只能在这里初始化
 */
DecodeChannel::DecodeChannel(int requestedChannelIndex, size_t requestedQueueCapacityFrameCount)
    : channelIndex(requestedChannelIndex), logName("ch" + std::to_string(requestedChannelIndex)),
      frameQueue(requestedQueueCapacityFrameCount) {}

/**
 * @brief 打开这一路的码流文件，创建解码器
 * @param[in] streamPath  码流文件路径
 * @param[in] codingType  码流格式
 * @return true = 成功；false = 失败
 * @note 直接转给 DecodeStage::open，日志名用 "chN"
 */
bool DecodeChannel::open(const char* streamPath, MppCodingType codingType) {
    return decodeStage.open(streamPath, codingType, logName.c_str());
}

/**
 * @brief 解码线程的主循环
 * @return 无
 * @note 第 1 步 解一帧；第 2 步 按设置人为停顿；第 3 步 放进队列
 */
void DecodeChannel::runDecodeLoop() {
    LOGD(kTag, "%s", "runDecodeLoop");
    const int setNameRet = pthread_setname_np(pthread_self(), logName.c_str());
    if (setNameRet != 0) {
        LOGW(kTag, "给线程起名失败，错误码 %d", setNameRet);
    }
    const long decodeThreadTid = syscall(SYS_gettid);
    LOGI(kTag, "        解码线程名称:%s, TID : %ld", logName.c_str(), decodeThreadTid);
    while (true) {
        // 第 1 步 解一帧。解完了 → 告诉队列"不会再放了"；出错 → 叫停整个流程
        MppFramePtr decodedFramePtr;
        const DecodeFrameResult decodeFrameResult = decodeStage.decodeNextFrame(decodedFramePtr);
        if (decodeFrameResult == DecodeFrameResult::EndOfStream) {
            frameQueue.closeInput();
            isDecodeLoopEndedOk = true;
            return;
        }
        if (decodeFrameResult == DecodeFrameResult::Error) {
            frameQueue.abort(); // 叫醒正在等这个队列的拼图线程，让它也退出
            isDecodeLoopEndedOk = false;
            return;
        }

        // 第 2 步 人为停顿（M5）。getDecodedFrameCount 已经把这一帧算进去了，减 1 才是这一帧的序号
        if (decodeStallAtFrameIndex >= 0 && decodeStage.getDecodedFrameCount() - 1 == decodeStallAtFrameIndex) {
            LOGI(logName.c_str(), "人为停顿 %d ms（第 %d 帧之前）", decodeStallDurationMs, decodeStallAtFrameIndex);
            usleep(static_cast<useconds_t>(decodeStallDurationMs) * 1000); // usleep 的单位是微秒
        }

        // 第 3 步 放进队列。std::move：所有权交给队列。push 返回 false = 被别人叫停了
        if (!frameQueue.push(std::move(decodedFramePtr))) {
            isDecodeLoopEndedOk = false;
            return;
        }
        size_t qSize = frameQueue.getSize();
       // LOGI(kTag, "        队列大小 %lu", qSize);
    }
}
