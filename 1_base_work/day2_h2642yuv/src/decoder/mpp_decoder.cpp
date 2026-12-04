#include "decoder/mpp_decoder.h"

#include <chrono>
#include <cstdio>
#include <thread>

MppDecoder::~MppDecoder() {
    // reset：清掉解码器里还没输出的帧和没解完的码流，让 mpp_destroy 时没有残留任务。
    // 只调 reset，ctx 本身由 decoderCtxPtr 析构时 mpp_destroy
    if (decoderCtxPtr) {
        decoderApi->reset(decoderCtxPtr.get());
    }
}

bool MppDecoder::init(MppCodingType codingType) {
    // 第 1 步 创建 MPP 实例：拿到 ctx（这个解码器实例）和 mpi（操作它的函数表）
    MppCtx rawCtx = nullptr;
    if (mpp_create(&rawCtx, &decoderApi) != MPP_OK) {
        printf("[decoder] mpp_create 失败\n");
        return false;
    }
    decoderCtxPtr.reset(rawCtx); // 从这里起 ctx 归 decoderCtxPtr 管，后面任何一步失败 return 都会自动 mpp_destroy

    // 第 2 步 初始化成解码器（MPP_CTX_DEC），并告诉它码流格式
    if (mpp_init(rawCtx, MPP_CTX_DEC, codingType) != MPP_OK) {
        printf("[decoder] mpp_init 失败，codingType=%d\n", static_cast<int>(codingType));
        return false;
    }

    // 第 3 步 配置解码参数，套路是 get → 改 → set
    MppDecCfg rawCfg = nullptr;
    mpp_dec_cfg_init(&rawCfg);
    MppDecCfgPtr decoderCfgPtr(rawCfg); // 配置对象只在这个函数里用，离开函数自动释放

    // 3.1 先把解码器当前（默认）的配置读到 cfg 里
    if (decoderApi->control(rawCtx, MPP_DEC_GET_CFG, rawCfg) != MPP_OK) {
        printf("[decoder] MPP_DEC_GET_CFG 失败\n");
        return false;
    }
    // 3.2 split_parse = 1：打开 MPP 内部分帧器。
    //     我们按 4 KB 一块送码流，块的边界不在帧边界上；分帧器负责在码流里找 NALU 起始码，拼出完整的帧
    if (mpp_dec_cfg_set_u32(rawCfg, "base:split_parse", 1) != MPP_OK) {
        printf("[decoder] 设置 base:split_parse 失败\n");
        return false;
    }
    // 3.3 把改好的配置写回解码器
    if (decoderApi->control(rawCtx, MPP_DEC_SET_CFG, rawCfg) != MPP_OK) {
        printf("[decoder] MPP_DEC_SET_CFG 失败\n");
        return false;
    }

    // 第 4 步 准备一个空的 MppPacket，之后每次 putPacket 只改它的地址和长度
    MppPacket rawPacket = nullptr;
    if (mpp_packet_init(&rawPacket, nullptr, 0) != MPP_OK) {
        printf("[decoder] mpp_packet_init 失败\n");
        return false;
    }
    packetPtr.reset(rawPacket);

    printf("[decoder] 解码器初始化完成，codingType=%d\n", static_cast<int>(codingType));
    return true;
}

PutPacketResult MppDecoder::putPacket(const uint8_t *streamData, size_t streamSizeBytes, bool isEos) {
    MppPacket packet = packetPtr.get();

    // 第 1 步 让 packet 指向这段码流。
    // MppPacket 有两组位置信息：
    //   data / size：整块 buffer 的起始地址和容量
    //   pos / length：还没被解码器消费的那部分的起始地址和长度
    // 新的一包整包都没消费，所以 pos = data、length = size。
    // mpp_packet_set_data 的参数是 void*（不带 const），这里 const_cast 去掉 const：
    // MPP 只读这段数据（读完拷贝进自己的 buffer，见 mpp/mpp.cpp 的 Mpp::put_packet），不会往里写
    void *writableData = const_cast<uint8_t *>(streamData);
    mpp_packet_set_data(packet, writableData);
    mpp_packet_set_size(packet, streamSizeBytes);
    mpp_packet_set_pos(packet, writableData);
    mpp_packet_set_length(packet, streamSizeBytes);

    // 第 2 步 设置 EOS 标志。packet 是复用的，不是最后一包时要清掉，免得残留上一次的标志
    if (isEos) {
        mpp_packet_set_eos(packet);
    } else {
        mpp_packet_clr_eos(packet);
    }

    // 第 3 步 送进解码器。输入队列满时 MPP 返回 MPP_ERR_BUFFER_FULL，数据没被拿走，稍后原样再送
    MPP_RET ret = decoderApi->decode_put_packet(decoderCtxPtr.get(), packet);
    if (ret == MPP_OK) {
        return PutPacketResult::Accepted;
    }
    if (ret == MPP_ERR_BUFFER_FULL) {
        return PutPacketResult::QueueFull;
    }
    printf("[decoder] decode_put_packet 失败 ret=%d\n", static_cast<int>(ret));
    return PutPacketResult::Error;
}

GetFrameResult MppDecoder::getFrame(MppFramePtr &decodedFramePtr) {
    int timeoutRetryCount = 0;

    while (true) {
        // 第 1 步 问解码器要一帧。没有输出时 rawFrame 保持 nullptr
        MppFrame rawFrame = nullptr;
        MPP_RET ret = decoderApi->decode_get_frame(decoderCtxPtr.get(), &rawFrame);

        // 1.1 超时：解码器还在忙，等 1 ms 再问，最多问 kGetFrameTimeoutRetryCount 次
        if (ret == MPP_ERR_TIMEOUT) {
            if (timeoutRetryCount < kGetFrameTimeoutRetryCount) {
                timeoutRetryCount++;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            return GetFrameResult::NoFrameYet;
        }
        if (ret != MPP_OK) {
            printf("[decoder] decode_get_frame 失败 ret=%d\n", static_cast<int>(ret));
            return GetFrameResult::Error;
        }
        if (rawFrame == nullptr) {
            return GetFrameResult::NoFrameYet;
        }

        // 第 2 步 先交给 unique_ptr 管：不管下面走哪条路，这一帧都会被 mpp_frame_deinit
        MppFramePtr framePtr(rawFrame);

        // 第 3 步 info change 帧不是图像，是解码器在说“我知道宽高了，请给我准备帧 buffer”。
        // 处理完后 framePtr 在这次循环结束时自动释放，接着取下一帧
        if (mpp_frame_get_info_change(rawFrame)) {
            if (!handleInfoChange(rawFrame)) {
                return GetFrameResult::Error;
            }
            continue;
        }

        // 第 4 步 正常的图像帧：把所有权交给调用方
        decodedFramePtr = std::move(framePtr);
        return GetFrameResult::GotFrame;
    }
}

bool MppDecoder::handleInfoChange(MppFrame infoChangeFrame) {
    // 第 1 步 读出解码器要求的图像参数
    RK_U32 width = mpp_frame_get_width(infoChangeFrame);           // 图像宽（像素）
    RK_U32 height = mpp_frame_get_height(infoChangeFrame);         // 图像高（像素）
    RK_U32 horStride = mpp_frame_get_hor_stride(infoChangeFrame);  // 一行在内存里占多少字节（宽按硬件要求对齐后）
    RK_U32 verStride = mpp_frame_get_ver_stride(infoChangeFrame);  // 高按硬件要求对齐后的行数
    size_t frameBufSizeBytes = mpp_frame_get_buf_size(infoChangeFrame); // 一帧需要的 buffer 字节数
    printf("[decoder] info change：%ux%u，stride %ux%u，单帧 buffer %zu 字节\n", width, height, horStride, verStride,
           frameBufSizeBytes);

    // 第 2 步 准备帧 BufferGroup
    if (!frameGroupPtr) {
        // 2.1 第一次：创建一个 internal 模式的 BufferGroup。
        //     internal = buffer 由 MPP 按需从内核申请；MPP_BUFFER_TYPE_ION = 申请的是 DMA 物理内存，硬件能直接读写
        MppBufferGroup rawGroup = nullptr;
        if (mpp_buffer_group_get_internal(&rawGroup, MPP_BUFFER_TYPE_ION) != MPP_OK) {
            printf("[decoder] mpp_buffer_group_get_internal 失败\n");
            return false;
        }
        frameGroupPtr.reset(rawGroup);
    } else {
        // 2.2 码流中途换了分辨率又来一次 info change：清掉旧尺寸的 buffer，group 本身继续用
        mpp_buffer_group_clear(frameGroupPtr.get());
    }

    // 2.3 限制这个池：每块 frameBufSizeBytes 字节，最多 kFrameBufferCount 块（官方 demo 叫 half internal 模式）
    if (mpp_buffer_group_limit_config(frameGroupPtr.get(), frameBufSizeBytes, kFrameBufferCount) != MPP_OK) {
        printf("[decoder] mpp_buffer_group_limit_config 失败\n");
        return false;
    }

    // 第 3 步 把这个池交给解码器，之后解码器从这里取 buffer 存放解出来的图像
    if (decoderApi->control(decoderCtxPtr.get(), MPP_DEC_SET_EXT_BUF_GROUP, frameGroupPtr.get()) != MPP_OK) {
        printf("[decoder] MPP_DEC_SET_EXT_BUF_GROUP 失败\n");
        return false;
    }

    // 第 4 步 告诉解码器：buffer 准备好了，可以继续解码
    if (decoderApi->control(decoderCtxPtr.get(), MPP_DEC_SET_INFO_CHANGE_READY, nullptr) != MPP_OK) {
        printf("[decoder] MPP_DEC_SET_INFO_CHANGE_READY 失败\n");
        return false;
    }
    return true;
}
