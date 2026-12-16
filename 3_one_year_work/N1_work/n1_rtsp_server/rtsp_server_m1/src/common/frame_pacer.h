#pragma once

#include <chrono>
#include <cstdint>

/**
 * 按帧率节流：第 k 帧应该在 start() 之后 k / fps 秒发出，没到点就睡。
 * 文件源要节流，否则几十 MB 的文件一瞬间就发完了；摄像头源（实时）不用节流。
 */
class FramePacer {
public:
    /**
     * @brief 记下第 0 帧的时刻
     * @return 无
     */
    void start();

    /**
     * @brief 睡到第 frameIndex 帧应该发出的时刻；已经过了就立即返回
     * @param[in] frameIndex      第几帧（从 0 开始）
     * @param[in] framesPerSecond 帧率
     * @return 无
     * @note 按“起点 + k / fps”算绝对时刻，不是每帧睡固定 33 ms：某一帧发慢了，后面的会追回来，误差不累积
     */
    void sleepUntilFrame(int64_t frameIndex, int framesPerSecond);

private:
    std::chrono::steady_clock::time_point startTime; // 第 0 帧的时刻，start() 时记下
};
