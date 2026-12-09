//
// Created by DEV on 2026/11/27.
//

#include "decoder/mpp_decoder.h"

#include "common/log.h"
#include <utility> // std::move

static const char* const kTag = "MppDecoder";

/**
 * @brief 创建并配置解码器
 * @param[in] codingType        码流格式
 * @param[in] requestedLogName  日志里的路名
 * @return true = 成功；false = 失败
 * @note 第 1 步 mpp_create；第 2 步 mpp_init；第 3 步 打开 split_parse
 */
bool MppDecoder::open(MppCodingType codingType, const char* requestedLogName) {
    if (decoderCtx) {
        LOGE(kTag, "open 只能调用一次");
        return false;
    }
    logName = requestedLogName;

    // 第 1 步 mpp_create：创建一个 MPP 实例，写回两样东西：
    // decoderCtx（实例句柄，后面每个调用都要带上）和 decoderApi（函数表，送码流、取帧、control 都通过它调用）。
    // 这时还没决定是编码还是解码
    MPP_CHECK(mpp_create(&decoderCtx, &decoderApi), false);

    // 第 2 步 mpp_init：定下这个实例是解码器（MPP_CTX_DEC）、解什么格式（codingType）。
    // 不设置超时的话，解码器的送和取默认都不阻塞（mpp.cpp:169～173）
    MPP_CHECK(mpp_init(decoderCtx, MPP_CTX_DEC, codingType), false);

    // 第 3 步 打开 split_parse（内部分帧）
    // 3-1 mpp_dec_cfg_init：申请一个空的配置对象
    MPP_CHECK(mpp_dec_cfg_init(&decoderCfg), false);
    // 3-2 MPP_DEC_GET_CFG：把解码器当前的配置读进 decoderCfg，后面只改要改的那一项，其余保持默认
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_GET_CFG, decoderCfg), false);
    // 3-3 base:split_parse = 1：字面意思是"由解码器负责切分码流"。
    // 作用：我们按 64 KB 一块送码流，一块里可能有半帧、也可能有好几帧，解码器自己找帧边界重新分帧
    // （《MPP 开发参考》3.1.1 节"输入码流的形式"）。不开的话，每次送进去的必须正好是完整的一帧
    MPP_CHECK(mpp_dec_cfg_set_u32(decoderCfg, "base:split_parse", 1), false);
    // 3-4 MPP_DEC_SET_CFG：把改好的配置写回解码器
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_CFG, decoderCfg), false);
    return true;
}

/**
 * @brief 把一块码流送进解码器，不阻塞
 * @param[in] packetData       码流数据
 * @param[in] packetSizeBytes  数据长度，单位字节
 * @param[in] isEos            true = 最后一块
 * @return Accepted / Full / Error
 * @note 第 1 步 包装成 MppPacket；第 2 步 decode_put_packet
 */
PutPacketResult MppDecoder::putPacket(const uint8_t* packetData, size_t packetSizeBytes, bool isEos) {
    // 第 1 步 mpp_packet_init：把我们的内存包装成 MppPacket，只记下地址和长度，不拷贝、不申请内存。
    // 它的参数是 void*（不带 const），所以要 const_cast 去掉 const；解码器只读这块内存，不会改它
    MppPacket rawPacket = nullptr;
    MPP_CHECK(mpp_packet_init(&rawPacket, const_cast<uint8_t*>(packetData), packetSizeBytes), PutPacketResult::Error);
    MppPacketPtr packetPtr(rawPacket); // 函数返回时 mpp_packet_deinit，只释放 MppPacket 这个描述
    if (isEos) {
        // mpp_packet_set_eos：给包打上"码流结束"标志。解码器看到它就把缓存的帧全部吐出来，最后一帧带 EOS 标志
        mpp_packet_set_eos(packetPtr.get());
    }

    // 第 2 步 decode_put_packet：送给解码器。
    // 收下时 MPP 会把数据拷一份到它自己的内存（mpp.cpp:434～439），所以返回后 packetData 可以复用；
    // 输入队列满了时（非阻塞模式）返回 MPP_ERR_BUFFER_FULL（mpp.cpp:420），这块数据没被收下，要重送
    const MPP_RET putPacketRet = decoderApi->decode_put_packet(decoderCtx, packetPtr.get());
    if (putPacketRet == MPP_OK) {
        return PutPacketResult::Accepted;
    }
    if (putPacketRet == MPP_ERR_BUFFER_FULL) {
        return PutPacketResult::Full;
    }
    LOGE(kTag, "[%s] decode_put_packet ret=%d", logName.c_str(), static_cast<int>(putPacketRet));
    return PutPacketResult::Error;
}

/**
 * @brief 从解码器取走一帧，不阻塞
 * @param[out] decodedFramePtr  取到的帧
 * @return GotFrame / NoFrameYet / Error
 * @note 循环的原因：取到 info change 帧时，处理完还要接着取，直到取到真正的画面帧或者取不到
 */
TakeFrameResult MppDecoder::takeFrame(MppFramePtr& decodedFramePtr) {
    while (true) {
        // 第 1 步 decode_get_frame：非阻塞模式下，没有解好的帧时返回 MPP_OK，但 rawFrame 仍是 nullptr。
        // 取到的帧归我们了，用完要 mpp_frame_deinit（交给 MppFramePtr 管）
        MppFrame rawFrame = nullptr;
        MPP_CHECK(decoderApi->decode_get_frame(decoderCtx, &rawFrame), TakeFrameResult::Error);
        if (!rawFrame) {
            return TakeFrameResult::NoFrameYet;
        }
        MppFramePtr rawFramePtr(rawFrame);

        // 第 2 步 info change 帧：字面意思是"码流信息变了"。解码器解出 SPS（宽高等）后先给这样一帧，
        // 没有画面，只带宽高、stride 和每帧 buffer 的大小，等我们准备好 buffer 组才开始真正解码
        if (mpp_frame_get_info_change(rawFrame)) {
            if (!prepareBufferGroupForInfoChange(rawFrame)) {
                return TakeFrameResult::Error;
            }
            continue; // rawFramePtr 在这里析构，info change 帧被释放
        }

        // 第 3 步 普通帧（或只带 EOS 的空帧）交给调用者。std::move：把所有权转给 decodedFramePtr，rawFramePtr 变空
        decodedFramePtr = std::move(rawFramePtr);
        return TakeFrameResult::GotFrame;
    }
}

/**
 * @brief 按 info change 帧里的大小准备 buffer 组，交给解码器，再告诉解码器"准备好了"
 * @param[in] infoChangeFrame  info change 帧
 * @return true = 成功；false = 失败
 * @note 第 1 步 读参数；第 2 步 建（或清空）buffer 组并限额；第 3 步 交给解码器，并通知它继续解。
 *       这是《MPP 开发参考》3.3.2 节的"模式二：半内部分配模式"（mpi_dec_test 的默认做法）：
 *       组由我们建、buffer 由 MPP 在组里申请，所以能用 limit_config 限制解码器最多占多少块内存
 */
bool MppDecoder::prepareBufferGroupForInfoChange(MppFrame infoChangeFrame) {
    // 第 1 步 读参数。buf_size 是解码器算好的每帧 buffer 要多大（按 stride 算，还可能带额外信息），直接用它
    const RK_U32 width          = mpp_frame_get_width(infoChangeFrame);
    const RK_U32 height         = mpp_frame_get_height(infoChangeFrame);
    const RK_U32 horStride      = mpp_frame_get_hor_stride(infoChangeFrame);
    const RK_U32 verStride      = mpp_frame_get_ver_stride(infoChangeFrame);
    const size_t frameSizeBytes = mpp_frame_get_buf_size(infoChangeFrame);
    infoChangeCount++;
    LOGI(kTag, "[%s] info change：%ux%u，stride %ux%u，buf_size %zu", logName.c_str(), width, height, horStride,
        verStride, frameSizeBytes);

    // 第 2 步 建（或清空）buffer 组
    if (bufferGroupPtr) {
        // 不是第一次：mpp_buffer_group_clear 把组里的 buffer 都放掉，下面按新大小重新限额
        MPP_CHECK(mpp_buffer_group_clear(bufferGroupPtr.get()), false);
    } else {
        // 第一次：mpp_buffer_group_get_internal 建一个"内部分配"的组，buffer 由 MPP 自己申请。
        // MPP_BUFFER_TYPE_DRM：从 DRM 驱动申请 DMA 内存，每块都有 dma-buf fd，RGA 能直接用这个 fd 读（零拷贝）
        MppBufferGroup rawBufferGroup = nullptr;
        MPP_CHECK(mpp_buffer_group_get_internal(&rawBufferGroup, MPP_BUFFER_TYPE_DRM), false);
        bufferGroupPtr.reset(rawBufferGroup);
    }
    // mpp_buffer_group_limit_config：只是记下"每块多大、最多几块"（mpp_buffer.cpp:447～448），不立刻申请内存。
    // 解码器要用时才申请，达到上限后要等下游还回来一块才能解下一帧
    MPP_CHECK(mpp_buffer_group_limit_config(bufferGroupPtr.get(), frameSizeBytes, kFrameBufferCount), false);

    // 第 3 步 交给解码器
    // MPP_DEC_SET_EXT_BUF_GROUP：字面意思是"设置外部 buffer 组"，告诉解码器解出来的帧放在这个组的 buffer 里
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_EXT_BUF_GROUP, bufferGroupPtr.get()), false);
    // MPP_DEC_SET_INFO_CHANGE_READY：告诉解码器"info change 处理完了"，它才会接着往下解
    MPP_CHECK(decoderApi->control(decoderCtx, MPP_DEC_SET_INFO_CHANGE_READY, nullptr), false);
    return true;
}

/**
 * @brief 销毁解码器，释放配置
 * @return 无
 * @note mpp_destroy 会停掉解码器内部线程、释放实例。buffer 组由成员 bufferGroupPtr 在这之后释放
 */
MppDecoder::~MppDecoder() {
    if (decoderCfg) {
        mpp_dec_cfg_deinit(decoderCfg);
    }
    if (decoderCtx) {
        mpp_destroy(decoderCtx);
    }
}
