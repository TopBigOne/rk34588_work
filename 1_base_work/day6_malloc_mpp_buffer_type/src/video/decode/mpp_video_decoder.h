#pragma once

#include <cstddef> // size_t
#include <cstdint> // uint8_t、int64_t
#include <memory>  // std::unique_ptr
#include <mutex>
#include <rockchip/rk_mpi.h>
#include <unordered_set>

#include "common/mpp_utils.h"
#include "video/frame_buffer_mode/frame_buffer_mode.h"

/** feedPacket() / feedEndOfStream() 的结果 */
enum class FeedResult {
    Sent,  // 送进去了
    Full,  // 解码器的输入队列满了，这个包没送进去：先取几帧出来，再送同一个包
    Error, // 出错
};

/** getFrame() 的结果 */
enum class GetFrameResult {
    Frame, // 取到一帧（可能带画面，也可能是只带 EOS 标志的空帧）
    None,  // 现在没有帧可取
    Error, // 出错
};

/**
 * @brief MPP 视频硬解：一次送一整帧的码流（带 pts），取出 NV12 画面；内部处理 info change；支持 seek 后 reset。
 *        输出图像的内存交给一个 FrameBufferMode 子类（4 种配置之一）准备
 * @note 和读裸 .h264 文件不一样：mp4 拆出来的每个包本来就是完整的一帧，所以**不打开** split_parse（内部分帧），
 *       一个包送一次。pts 跟着包送进去，MPP 原样带到解出来的帧上（B 帧重排后也对得上）。
 *       本类不知道 4 种配置的区别：handleInfoChange 只调 frameBufferModePtr->setUpFrameBuffers，区别都在子类里
 */
class MppVideoDecoder {
public:
    MppVideoDecoder() = default;

    /**
     * @brief 销毁解码器
     * @return 无
     * @note 顺序：先 mpp_destroy（解码器不再用任何 buffer）→ 再 releaseFrameBuffers（放掉 buffer 组 → 关掉外部分配的 dma-buf fd）
     */
    ~MppVideoDecoder();

    MppVideoDecoder(const MppVideoDecoder &) = delete;            // 不能复制：两个对象拿着同一个 MppCtx，会 destroy 两次
    MppVideoDecoder &operator=(const MppVideoDecoder &) = delete; // 同上

    /**
     * @brief 创建解码器
     * @param[in] codingType         码流格式：MPP_VIDEO_CodingAVC（H.264）或 MPP_VIDEO_CodingHEVC（H.265）
     * @param[in] requestedBufferModeKind  输出图像内存用哪种配置；按它新建对应的 FrameBufferMode 子类，真正分配在第一次 info change
     * @return true = 成功；false = 失败（已打印原因）
     * @note 只能调用一次。split_parse 设成 0：调用方保证一次送一整帧
     */
    bool init(MppCodingType codingType, FrameBufferModeKind requestedBufferModeKind);

    /**
     * @brief 送一整帧的码流（Annex B 格式）
     * @param[in] data       码流数据，以起始码 00 00 00 01 开头
     * @param[in] sizeBytes  字节数
     * @param[in] ptsUs      这一帧的显示时间，微秒；MPP 不管单位，原样带到输出帧上
     * @return Sent = 送进去了；Full = 输入队列满了，先 getFrame 再送同一个包；Error = 出错
     * @note decode_put_packet 会把数据复制到解码器内部，返回后 data 可以马上释放
     */
    FeedResult feedPacket(const uint8_t *data, size_t sizeBytes, int64_t ptsUs);

    /**
     * @brief 告诉解码器"码流结束了"（送一个只带 EOS 标志的空包）
     * @return Sent / Full / Error，含义同 feedPacket
     * @note 送完以后接着 getFrame，把剩下的帧都取出来，最后会取到一个带 EOS 标志的帧
     */
    FeedResult feedEndOfStream();

    /**
     * @brief 取一个输出帧；遇到 info change 在内部处理掉，接着取
     * @param[out] outputFramePtr  取到的帧，只有返回 Frame 时有效；释放它时 buffer 回到解码器用的组里
     * @return Frame = 取到一帧；None = 现在没有；Error = 出错
     * @note 不阻塞（MPP 默认的输出超时就是"没有就马上返回"）。
     *       取到的帧可能是只带 EOS 的空帧（没有 buffer），也可能带错误标志，调用方要判断。
     *       每取到一帧带画面的，顺便更新一次内存统计
     */
    GetFrameResult getFrame(MppFramePtr &outputFramePtr);

    /**
     * @brief 清空解码器：丢掉还没解的码流和还没取走的帧，回到"等下一个关键帧"的状态（seek 时调用）
     * @return true = 成功；false = 失败
     * @note 调用前，手里拿着的帧（MppFramePtr）可以先不放，reset 不会动它们的 buffer；
     *       buffer 组和宽高设置保留，不用重新 info change
     */
    bool reset();

    /**
     * @brief info change 发生了几次
     * @return 次数；正常的文件是 1 次（第一帧之前）
     * @note 用来验收
     */
    int getInfoChangeCount() const { return infoChangeCount; }

    /**
     * @brief 取一份内存统计的副本
     * @return 统计
     * @note 可以在别的线程（界面线程）调用：加锁复制，拿到的是最近一次更新时的值
     */
    FrameBufferStats getFrameBufferStats() const;

private:
    /**
     * @brief 处理 info change：让 FrameBufferMode 准备输出图像的内存，再告诉解码器"准备好了"
     * @param[in] infoChangeFrame  带 info change 标志的帧，从里面读宽高、stride、buffer 大小
     * @return true = 成功；false = 失败
     * @note 第 1 步 读新参数；第 2 步 frameBufferModePtr->setUpFrameBuffers；第 3 步 INFO_CHANGE_READY
     */
    bool handleInfoChange(MppFrame infoChangeFrame);

    /**
     * @brief 更新内存统计（加锁写）
     * @param[in] outputFrame  刚取到的帧，用来统计见过几块不同的 buffer；nullptr = 只刷新组的数字
     * @return 无
     * @note 在视频线程（调用 getFrame 的线程）里调用
     */
    void updateFrameBufferStats(MppFrame outputFrame);

    MppCtx decoderCtx = nullptr;     // 解码器实例
    MppApi *decoderApi = nullptr;    // 函数表：decode_put_packet、decode_get_frame、reset、control
    MppDecCfg decoderCfg = nullptr;  // 解码配置
    std::unique_ptr<FrameBufferMode> frameBufferModePtr; // 输出图像内存的准备方式（4 个子类之一），拿着 buffer 组和外部分配的 fd
    int infoChangeCount = 0;         // info change 发生了几次

    std::unordered_set<MppBuffer> seenOutputBuffers; // 输出帧里见过的 buffer（句柄），用来数解码器一共用了几块
    mutable std::mutex statsMutex;   // 保护 frameBufferStats（mutable：const 的 getFrameBufferStats 里也要加锁）
    FrameBufferStats frameBufferStats; // 内存统计
};
