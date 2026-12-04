#pragma once

#include <atomic>
#include <rockchip/rk_mpi.h>

#include "decoder/mpp_decoder.h"
#include "sink/yuv_file_writer.h"
#include "source/stream_file_reader.h"

/**
 * 解码主循环：读一块码流 → 送进解码器 → 把这期间解出来的帧都取走、写文件 → 再读下一块……
 * 直到解够帧数、解到 EOS，或者别的线程调了 requestStop()。
 *
 * 这个类只负责“流程和什么时候停”，不碰任何资源：
 * 读文件、解码、写文件分别交给 StreamFileReader、MppDecoder、YuvFileWriter，
 * 它们由 main() 创建，这里只保存引用（不拥有，不释放）。
 */
class DecodeLoop {
public:
    /**
     * @brief 把要用的三个部件和停止条件交给循环
     * @param[in,out] requestedReader 码流来源，循环里会一直读它、必要时 rewind
     * @param[in,out] requestedDecoder 已经 init() 成功的解码器
     * @param[in,out] requestedYuvWriter 已经 open() 成功的写文件对象；传 nullptr = 只解码不保存
     * @param[in] requestedTargetFrameCount 要解多少帧，含义同 DecodeConfig::targetFrameCount（>0 / 0 / <0）
     * @note 三个部件的寿命必须比 DecodeLoop 长（main() 里先创建它们，再创建 DecodeLoop）
     */
    DecodeLoop(StreamFileReader &requestedReader, MppDecoder &requestedDecoder, YuvFileWriter *requestedYuvWriter,
               int requestedTargetFrameCount);

    DecodeLoop(const DecodeLoop &) = delete;
    DecodeLoop &operator=(const DecodeLoop &) = delete;

    /**
     * @brief 跑解码循环，直到解够帧数、解到 EOS、出错或被 requestStop()
     * @note 会阻塞；main() 把它放在单独的线程里跑
     */
    void run();

    /**
     * @brief 让 run() 尽快退出（下一次检查停止标志时）
     * @note 可以在别的线程调用：标志是 std::atomic，两个线程同时读写不会出数据竞争
     */
    void requestStop();

    /**
     * @brief 已经解出来的图像帧数
     * @return 帧数（不含 info change 帧和不带图像的空 EOS 帧）
     * @note 在 run() 结束之后读
     */
    int getDecodedFrameCount() const { return decodedFrameCount; }

private:
    /**
     * @brief 把一块码流送进解码器（队列满就等 1 ms 重送），每送一次都把能取的帧取完
     * @param[in] chunk 这一块码流
     * @param[in] isEos true = 告诉解码器这是最后一包
     * @return true = 整个循环该结束了（解够帧数、拿到 EOS 帧、出错或被要求停止）；false = 接着读下一块
     */
    bool feedChunkAndDrainFrames(const StreamChunk &chunk, bool isEos);

    /**
     * @brief 连续调 getFrame()，把解码器当前能给的帧全部取走
     * @param[in] shouldWaitForEosFrame true = EOS 包已经送进去了，没取到 EOS 帧之前一直等，不退出
     * @param[out] hasReceivedEosFrame 取到了带 EOS 标志的帧时置 true（不会置回 false）
     * @return true = 正常；false = 解码器出错
     */
    bool drainFrames(bool shouldWaitForEosFrame, bool &hasReceivedEosFrame);

    /**
     * @brief 处理一帧解码结果：计数，帧没有错误时写进文件
     * @param[in] decodedFrame 解码出来的帧（只读，不负责释放）
     */
    void consumeDecodedFrame(MppFrame decodedFrame);

    /**
     * @brief 文件读完时要不要回到开头接着读
     * @return true = 要（无限循环，或者帧数还没解够）；false = 不要，把 EOS 告诉解码器
     */
    bool shouldLoopInput() const;

    /**
     * @brief 是不是已经满足停止条件
     * @param[in] hasReceivedEosFrame 是否已经取到 EOS 帧
     * @return true = 该停了
     */
    bool hasReachedTarget(bool hasReceivedEosFrame) const;

    StreamFileReader &reader;         ///< 码流来源（不拥有）
    MppDecoder &decoder;              ///< 解码器（不拥有）
    YuvFileWriter *yuvWriter;         ///< 写文件对象（不拥有）；nullptr = 不保存
    const int targetFrameCount;       ///< 要解多少帧（>0 / 0 / <0）
    int decodedFrameCount = 0;        ///< 已经解出来的图像帧数
    std::atomic<bool> isStopRequested{false}; ///< 别的线程要求停止
};
