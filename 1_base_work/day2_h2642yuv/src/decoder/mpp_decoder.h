#pragma once

#include <cstddef>
#include <cstdint>
#include <rockchip/rk_mpi.h>

#include "common/handle_ptrs.h"

/// putPacket() 的结果
enum class PutPacketResult {
    Accepted,  ///< 解码器收下了这包码流
    QueueFull, ///< 解码器输入队列满了，等一会儿再送同一包
    Error,     ///< 其他错误，不该再继续
};

/// getFrame() 的结果
enum class GetFrameResult {
    GotFrame,   ///< 拿到一帧（可能带 EOS 标志，也可能是不带图像的空 EOS 帧）
    NoFrameYet, ///< 等了约 30 ms 还没有输出，先去送下一包
    Error,      ///< 出错
};

/**
 * 一个 MPP 硬件解码器（简单接口：decode_put_packet / decode_get_frame）。
 *
 * 只做三件事：
 *   1. init()：创建并初始化解码器，打开内部分帧
 *   2. putPacket()：送一包码流进去
 *   3. getFrame()：取一帧出来；遇到 info change 在内部处理掉，调用方看不到
 *
 * 资源全部由成员的 unique_ptr 持有，析构时按“先用的人、后被用的东西”顺序释放（见成员声明处的说明）。
 */
class MppDecoder {
public:
    MppDecoder() = default;

    /**
     * @brief 先 reset 解码器清掉内部缓存，然后成员按声明的逆序自动释放
     * @note 释放顺序：decoderCtxPtr（mpp_destroy）→ packetPtr → frameGroupPtr
     */
    ~MppDecoder();

    // 解码器实例只能有一个主人，禁止拷贝（拷贝后两个对象会 mpp_destroy 同一个 ctx 两次）
    MppDecoder(const MppDecoder &) = delete;
    MppDecoder &operator=(const MppDecoder &) = delete;

    /**
     * @brief 创建 MPP 解码器（mpp_create + mpp_init），打开内部分帧（split_parse），准备一个可复用的 MppPacket
     * @param[in] codingType 码流格式，例如 MPP_VIDEO_CodingAVC（H.264）
     * @return true = 成功；false = 某一步失败（已打印是哪一步），已拿到的资源由析构函数释放
     * @note 每个对象只调一次
     */
    bool init(MppCodingType codingType);

    /**
     * @brief 把一段码流送进解码器
     * @param[in] streamData 码流起始地址。MPP 会把数据拷贝进自己的内部 buffer，函数返回后调用方可以覆盖这块内存
     * @param[in] streamSizeBytes 码流字节数
     * @param[in] isEos true = 这是最后一包，告诉解码器码流结束了，把缓存的帧都吐出来
     * @return Accepted = 收下了；QueueFull = 输入队列满，稍后用同样的参数再调一次；Error = 出错
     * @note 调用前必须 init() 成功
     */
    PutPacketResult putPacket(const uint8_t *streamData, size_t streamSizeBytes, bool isEos);

    /**
     * @brief 取一帧解码结果。遇到 info change 帧时，在内部分配帧 buffer、通知解码器继续，然后接着取
     * @param[out] decodedFramePtr 拿到的帧（只在返回 GotFrame 时写入）。帧由调用方持有，用完自动 mpp_frame_deinit
     * @return GotFrame = 拿到一帧；NoFrameYet = 暂时没有输出；Error = 出错
     * @note 拿到的帧可能没有图像 buffer（码流结束时的空 EOS 帧），使用前要检查 mpp_frame_get_buffer
     */
    GetFrameResult getFrame(MppFramePtr &decodedFramePtr);

private:
    /**
     * @brief 处理 info change：按帧里给出的大小准备帧 BufferGroup，交给解码器，再告诉解码器可以继续
     * @param[in] infoChangeFrame 带 info change 标志的帧（只读它的宽高、stride、单帧大小，不负责释放）
     * @return true = 成功；false = 某一步失败（已打印）
     */
    bool handleInfoChange(MppFrame infoChangeFrame);

    // ---- 成员声明的顺序就是析构的逆序：最下面的最先析构 ----

    /// 帧 BufferGroup：解码输出图像用的 DMA buffer 池，第一次 info change 时创建。
    /// 解码器（ctx）一直在用这里面的 buffer，所以必须在 ctx 销毁之后才释放 → 声明在最上面
    MppBufferGroupPtr frameGroupPtr;

    /// 复用的码流包：每次 putPacket 只改它指向的地址和长度，不重新创建
    MppPacketPtr packetPtr;

    /// 解码器实例，最先析构（mpp_destroy）
    MppCtxPtr decoderCtxPtr;

    /// MPI 函数表（decode_put_packet、decode_get_frame、control 等函数指针）。
    /// 由 mpp_create 返回，属于 ctx 的一部分，随 ctx 一起释放，不需要单独释放
    MppApi *decoderApi = nullptr;

    /// decode_get_frame 返回超时（MPP_ERR_TIMEOUT）时最多重试几次，每次等 1 ms
    static constexpr int kGetFrameTimeoutRetryCount = 30;

    /// 帧 BufferGroup 最多放几块 buffer（参考帧 + 正在输出的帧 + 余量），和官方 mpi_dec_test 一样是 24
    static constexpr int kFrameBufferCount = 24;
};
