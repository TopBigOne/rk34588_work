//
// Created by DEV on 2026/12/4.
//
#pragma once
#include "pipeline/decode_stage.h"
#include "pipeline/frame_queue.h"
#include <cstddef> // size_t
#include <string>

/**
 * 一路解码通道：一个解码段（DecodeStage）+ 一个帧队列（FrameQueue）。
 * runDecodeLoop 在自己的线程里跑：解出一帧就放进队列，拼图线程从队列里取。
 *
 *   解码线程：DecodeStage ──decodeNextFrame──→ FrameQueue ──pop / tryPopIfDue──→ 拼图线程
 */
class DecodeChannel {
public:
    /**
     * @brief 构造一路通道，还没打开码流
     * @param[in] requestedChannelIndex             第几路，从 0 开始；也决定贴在大图的第几个格子
     * @param[in] requestedQueueCapacityFrameCount  帧队列最多排几帧
     * @note 日志名按路号生成，例如 "ch0"
     */
    DecodeChannel(int requestedChannelIndex, size_t requestedQueueCapacityFrameCount);

    /**
     * @brief 打开这一路的码流文件，创建解码器
     * @param[in] streamPath  码流文件路径
     * @param[in] codingType  码流格式，MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
     * @return true = 成功；false = 失败（已打印原因）
     * @note 要在启动 runDecodeLoop 的线程之前调用
     */
    bool open(const char* streamPath, MppCodingType codingType);

    /**
     * @brief 设置这一路打时间戳用的帧率（M5 起），转给 DecodeStage
     * @param[in] fps  这一路码流的帧率；0 = 不打时间戳
     * @return 无
     * @note 要在启动 runDecodeLoop 的线程之前调用
     */
    void setPtsFrameRate(int fps) {
        decodeStage.setPtsFrameRate(fps);
    }

    /**
     * @brief 人为制造一次卡顿（M5 起）：模拟网络摄像头断流一会儿
     * @param[in] stallAtFrameIndex  第几帧（从 0 开始）放进队列之前停；-1 = 不停
     * @param[in] stallDurationMs    停多久，单位毫秒
     * @return 无
     * @note 要在启动 runDecodeLoop 的线程之前调用
     */
    void setDecodeStall(int stallAtFrameIndex, int stallDurationMs) {
        decodeStallAtFrameIndex = stallAtFrameIndex;
        decodeStallDurationMs   = stallDurationMs;
    }

    /**
     * @brief 解码线程的主循环：一帧一帧解出来放进队列，直到解完、出错或者被叫停
     * @return 无；结果用 isDecodeLoopOk 查
     * @note 解完时 closeInput（拼图线程取完剩下的帧就知道结束了）；解码出错时 abort（叫停整个流程）。
     *       放进队列时队列满了会等（背压）
     */
    void runDecodeLoop();

    /**
     * @brief 这一路的帧队列，拼图线程从这里取帧
     * @return 帧队列的引用
     * @note 队列自己加锁，两个线程可以同时用
     */
    FrameQueue& getFrameQueue() {
        return frameQueue;
    }

    /**
     * @brief 这一路的解码段，结束后用来读统计数字（解了几帧、错误帧、读了多少字节）
     * @return 解码段的只读引用
     * @note 解码线程结束（join）以后再读，否则数字还在变
     */
    const DecodeStage& getDecodeStage() const {
        return decodeStage;
    }

    /**
     * @brief 第几路
     * @return 路号，从 0 开始
     * @note 也是大图里格子的编号
     */
    int getChannelIndex() const {
        return channelIndex;
    }

    /**
     * @brief 解码线程是不是正常结束的
     * @return true = 码流解完了；false = 出错、被叫停，或者还没跑完
     * @note 解码线程 join 以后再读
     */
    bool isDecodeLoopOk() const {
        return isDecodeLoopEndedOk;
    }

private:
    const int channelIndex; // 第几路，从 0 开始
    std::string logName; // 日志里的路名，例如 "ch0"
    DecodeStage decodeStage; // 读码流 + 解码
    FrameQueue frameQueue; // 解好的帧排在这里，等拼图线程取
    bool isDecodeLoopEndedOk    = false; // runDecodeLoop 是不是因为"解完了"而结束
    int decodeStallAtFrameIndex = -1; // 第几帧放进队列之前人为停顿；-1 = 不停
    int decodeStallDurationMs   = 0; // 停多久，单位毫秒
};
