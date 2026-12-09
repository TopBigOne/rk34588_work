//
// Created by DEV on 2026/11/27.
//
#pragma once
#include "common/mpp_utils.h"
#include <cstddef>
#include <cstdint>
#include <rockchip/rk_mpi.h>
#include <string>

/** putPacket 的结果 */
enum class PutPacketResult {
    Accepted, // 解码器收下了这块码流（已经拷到它自己的内存里），调用者可以读下一块
    Full, // 解码器的输入队列满了，没收；过一会儿（先取走几帧）再送同一块
    Error, // 出错了（已打印原因）
};

/** takeFrame 的结果 */
enum class TakeFrameResult {
    GotFrame, // 取到一帧（可能是只带 EOS 标志、没有画面的空帧，调用者要自己判断）
    NoFrameYet, // 现在还没有解好的帧，过一会儿再取
    Error, // 出错了（已打印原因）
};

/**
 * MPP 硬件解码器（H.264 / H.265 → NV12）：码流一块块送进去，解好的帧一帧帧取出来。
 * 送和取都不阻塞，由调用者（DecodeStage）交替调用。
 * 解码帧的 buffer 来自本类自己建的 buffer 组（内存池），第一次 info change 时建好
 */
class MppDecoder {
public:
    MppDecoder() = default;
    /**
     * @brief 销毁解码器（mpp_destroy），释放配置
     * @return 无
     * @note 成员 bufferGroupPtr 在析构函数体执行完以后才析构，所以 buffer 组比 MppCtx 晚释放
     */
    ~MppDecoder();
    // 禁止拷贝：MppCtx 只能被一个对象拥有，拷贝后两个对象析构时会 mpp_destroy 两次
    MppDecoder(const MppDecoder&)            = delete;
    MppDecoder& operator=(const MppDecoder&) = delete;

    /**
     * @brief 创建并配置解码器：mpp_create → mpp_init → 打开内部分帧（split_parse）
     * @param[in] codingType        码流格式，MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
     * @param[in] requestedLogName  日志里用来区分是哪一路的名字，例如 "ch0"
     * @return true = 成功；false = 失败（已打印是哪个 MPP 调用失败）
     * @note 只能调用一次。失败时已经创建的 MppCtx 等由析构函数释放
     */
    bool open(MppCodingType codingType, const char* requestedLogName);

    /**
     * @brief 把一块码流送进解码器（decode_put_packet），不阻塞
     * @param[in] packetData       码流数据；不要求正好是一帧（开了 split_parse，解码器自己分帧）
     * @param[in] packetSizeBytes  数据长度，单位字节；可以是 0（最后一块只用来带 EOS）
     * @param[in] isEos            true = 这是最后一块，送完解码器会把剩下的帧都吐出来，最后给一个带 EOS 标志的帧
     * @return Accepted = 收下了；Full = 队列满了没收，稍后重送同一块；Error = 出错
     * @note 函数返回后 packetData 可以马上释放或改写：解码器收下时已经拷了一份（mpp.cpp:434～439 的 packet copy path）
     */
    PutPacketResult putPacket(const uint8_t* packetData, size_t packetSizeBytes, bool isEos);

    /**
     * @brief 从解码器取走一帧解好的画面（decode_get_frame），不阻塞
     * @param[out] decodedFramePtr  取到的帧；返回 GotFrame 时才有效。析构时帧的 buffer 回到解码器的内存池
     * @return GotFrame = 取到一帧；NoFrameYet = 还没有；Error = 出错
     * @note 遇到 info change 帧（解码器第一次知道宽高时给出来的、没有画面的帧）会在函数里处理掉，
     *       不交给调用者，然后接着取。取到的帧可能只带 EOS 标志、没有 buffer，调用者要用 mpp_frame_get_eos 判断
     */
    TakeFrameResult takeFrame(MppFramePtr& decodedFramePtr);

    /**
     * @brief 一共收到了几次 info change
     * @return 次数；正常一路码流只有 1 次（开头），中途分辨率变了会再多几次
     * @note 用来验收
     */
    int getInfoChangeCount() const {
        return infoChangeCount;
    }

private:
    /**
     * @brief 收到 info change 后，按新的帧大小准备 buffer 组，交给解码器，再告诉解码器"准备好了"
     * @param[in] infoChangeFrame  decode_get_frame 取到的 info change 帧（带宽高、stride、每帧 buffer 大小，没有画面）
     * @return true = 成功；false = 失败（已打印原因）
     * @note 第一次建 buffer 组；以后再来 info change 就清空旧组里的 buffer，按新大小重新限额
     */
    bool prepareBufferGroupForInfoChange(MppFrame infoChangeFrame);

    std::string logName; // 日志里区分是哪一路，例如 "ch0"
    MppBufferGroupPtr bufferGroupPtr; // 解码帧用的 buffer 组（内存池），第一次 info change 时建
    MppCtx decoderCtx    = nullptr; // 解码器实例的句柄，mpp_create 给的
    MppApi* decoderApi   = nullptr; // 解码器的函数表（decode_put_packet、decode_get_frame、control 等），mpp_create 给的
    MppDecCfg decoderCfg = nullptr; // 解码器配置对象，mpp_dec_cfg_init 申请，析构时 deinit
    int infoChangeCount  = 0; // 收到 info change 的次数
    // buffer 组最多放几块帧 buffer：解码器参考帧要占一些，还要留给下游（拼图队列）拿着没还的帧
    static constexpr int kFrameBufferCount = 24;
};
