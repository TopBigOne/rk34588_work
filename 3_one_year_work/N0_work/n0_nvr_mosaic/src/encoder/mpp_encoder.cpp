//
// Created by DEV on 2026/11/26.
//

#include "encoder/mpp_encoder.h"

#include "common/log.h"

static const char* const kTag = "MppEncoder";

// 设置一项 int 参数，失败就 return false。只在 open 里用。
// mpp_enc_cfg_set_s32 只改 encoderCfg 这个配置对象，要等后面 MPP_ENC_SET_CFG 才真正交给编码器
#define SET_CFG_S32(key, value) MPP_CHECK(mpp_enc_cfg_set_s32(encoderCfg, key, value), false)

/**
 * @brief 创建并配置编码器
 * @param[in] requestedConfig  编码参数
 * @return true = 成功；false = 失败
 * @note 第 1 步 mpp_create + 输出阻塞；第 2 步 mpp_init + 读出默认配置；第 3～5 步 改配置；
 *       第 6 步 写回配置；第 7 步 每个 IDR 前带码流头
 */
bool MppEncoder::open(const EncoderConfig& requestedConfig) {
    if (encoderCtx) {
        LOGE(kTag, "open 只能调用一次");
        return false;
    }
    config = requestedConfig;

    // 第 1 步 mpp_create：创建 MPP 实例，写回实例句柄 encoderCtx 和函数表 encoderApi
    MPP_CHECK(mpp_create(&encoderCtx, &encoderApi), false);
    // MPP_SET_OUTPUT_TIMEOUT = MPP_POLL_BLOCK：取码流（encode_get_packet）时没编完就一直等。
    // 编码器的输出默认是不阻塞的（mpp.cpp:217～218），不改的话刚送进去就取，常常取到空。
    // 必须在 mpp_init 之前设置：mpp_init 里只在"还没设置过"时才填默认值
    MppPollType outputTimeout = MPP_POLL_BLOCK;
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_SET_OUTPUT_TIMEOUT, &outputTimeout), false);

    // 第 2 步 mpp_init：定下是编码器（MPP_CTX_ENC）、编什么格式
    MPP_CHECK(mpp_init(encoderCtx, MPP_CTX_ENC, config.codingType), false);
    // mpp_enc_cfg_init 申请一个空的配置对象；MPP_ENC_GET_CFG 把编码器当前（默认）配置读进来，后面只改要改的项
    MPP_CHECK(mpp_enc_cfg_init(&encoderCfg), false);
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_CFG, encoderCfg), false);

    // 第 3 步 prep（preprocess，输入预处理）：输入画面的宽高、stride、格式。stride 必须和输入 buffer 的实际排布一致，
    // 否则编码器按错的行宽读，画面会斜
    horStride = config.horStride > 0 ? config.horStride : ALIGN(config.width, 16);
    verStride = config.verStride > 0 ? config.verStride : ALIGN(config.height, 16);
    SET_CFG_S32("prep:width", config.width);
    SET_CFG_S32("prep:height", config.height);
    SET_CFG_S32("prep:hor_stride", horStride);
    SET_CFG_S32("prep:ver_stride", verStride);
    SET_CFG_S32("prep:format", MPP_FMT_YUV420SP); // 输入是 NV12

    // 第 4 步 rc（rate control，码率控制）。输入、输出帧率一样（flex = 0 表示固定帧率，帧率 = num / denom），
    // 码率在目标值上下浮动：CBR 允许 15/16～17/16 倍，其他模式下限放宽到 1/16
    SET_CFG_S32("rc:mode", config.rcMode);
    SET_CFG_S32("rc:fps_in_flex", 0);
    SET_CFG_S32("rc:fps_in_num", config.fps);
    SET_CFG_S32("rc:fps_in_denom", 1);
    SET_CFG_S32("rc:fps_out_flex", 0);
    SET_CFG_S32("rc:fps_out_num", config.fps);
    SET_CFG_S32("rc:fps_out_denom", 1);
    const int minBps = config.rcMode == MPP_ENC_RC_MODE_CBR ? config.bps * 15 / 16 : config.bps / 16;
    SET_CFG_S32("rc:bps_target", config.bps);
    SET_CFG_S32("rc:bps_max", config.bps * 17 / 16);
    SET_CFG_S32("rc:bps_min", minBps);
    SET_CFG_S32("rc:gop", config.gop); // GOP：两个 I 帧之间隔多少帧

    // 第 5 步 codec：编码格式。h264:* 只对 H.264 有效；H.265 的 profile、level 不设置就用默认值
    SET_CFG_S32("codec:type", config.codingType);
    if (config.codingType == MPP_VIDEO_CodingAVC) {
        SET_CFG_S32("h264:profile", 100); // 100 = High profile
        SET_CFG_S32("h264:cabac_en", 1); // 用 CABAC 熵编码（High profile 支持），比 CAVLC 压缩率高
        SET_CFG_S32("h264:cabac_idc", 0); // CABAC 的初始化表编号，0～2，0 是常用值
    }

    // 第 6 步 MPP_ENC_SET_CFG：把改好的配置一次性写回编码器
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_CFG, encoderCfg), false);

    // 第 7 步 MPP_ENC_HEADER_MODE_EACH_IDR：字面意思是"每个 IDR 帧前都带一份码流头（VPS/SPS/PPS）"。
    // 作用：推流时客户端从任意一个 I 帧开始拉流也能解。
    // 第 1 帧不会和 takeStreamHeader 取走的那份重复：MPP_ENC_GET_HDR_SYNC 会记下"头已被取走"，
    // 第 1 个 IDR 就不再带头（mpp_enc_impl.cpp:1007、:1540）。2026-12-08 实测：31 个 IDR，各带一份头
    MppEncHeaderMode headerMode = MPP_ENC_HEADER_MODE_EACH_IDR;
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_SET_HEADER_MODE, &headerMode), false);
    return true;
}

/**
 * @brief 取走码流头，拷进 streamHeader
 * @param[out] streamHeader  码流头的字节
 * @return true = 成功；false = 失败
 * @note 第 1 步 准备空间；第 2 步 MPP_ENC_GET_HDR_SYNC；第 3 步 拷出有效数据
 */
bool MppEncoder::takeStreamHeader(std::vector<uint8_t>& streamHeader) {
    // 第 1 步 准备一块空间，给编码器写码流头
    // headerBuffer：我们自己申请的一块临时内存，64 KB，编码器把码流头拷到这里。
    // 大小合不合适：码流头（H.264 是 SPS + PPS，H.265 多一个 VPS）一般只有几十到一百多字节（2026-12-08
    // 上板实测 H.265 是 83 字节），64 KB 是留足余量，不会不够。它是局部变量，函数返回就释放，
    // 每路编码器启动时只调用一次，所以 NVR、IPC 里开多路也不会长期占内存；真正留下来的只有 streamHeader 里那几十字节
    std::vector<uint8_t> headerBuffer(64 * 1024);
    MppPacket rawPacket = nullptr;
    // mpp_packet_init：把我们的内存包装成 MppPacket（只记下地址和大小，不拷贝、不另外申请内存），
    // 所以 headerBuffer 必须活得比 packet 久：packetPtr 后定义、先析构，满足这个要求
    MPP_CHECK(mpp_packet_init(&rawPacket, headerBuffer.data(), headerBuffer.size()), false);
    MppPacketPtr packetPtr(rawPacket);
    // 有效数据长度清 0：init 后 length 默认等于整块大小，清 0 表示"里面还没有数据"，编码器从开头往里写
    mpp_packet_set_length(packetPtr.get(), 0);

    // 第 2 步 让编码器把码流头写进 packet
    // MPP_ENC_GET_HDR_SYNC：control 命令，字面意思是"同步地取码流头（header）"。
    // 编码器按前面 MPP_ENC_SET_CFG 设好的参数生成 VPS/SPS/PPS，拷进我们给的 packet，
    // control 返回时数据已经拷完（这就是 SYNC 的意思），线程安全。必须在 SET_CFG 之后调用。
    // 解决的问题：解码器要先拿到 SPS/PPS（宽高、profile 等）才能解后面的帧，所以码流文件开头要先写一份；
    // 以后做 RTSP 时，SDP 里也要放它。
    // 为什么不用旧命令 MPP_ENC_GET_EXTRA_INFO：旧命令返回的是 MPP 内部的 packet，多线程时可能
    // 正被别的 control 改写，不安全，官方文档标为不推荐（见《MPP 开发参考》3.5.2 节 MPP_ENC_GET_HDR_SYNC 一条）
    MPP_CHECK(encoderApi->control(encoderCtx, MPP_ENC_GET_HDR_SYNC, packetPtr.get()), false);

    // 第 3 步 把有效的那几十字节拷进 streamHeader（pos 是数据开头，length 是编码器写进去的字节数）
    const uint8_t* headerStart = static_cast<const uint8_t*>(mpp_packet_get_pos(packetPtr.get()));
    streamHeader.assign(headerStart, headerStart + mpp_packet_get_length(packetPtr.get()));
    return true;
}

/**
 * @brief 编一帧：送进编码器，等它编完，把码流拷进 encodedPacket
 * @param[in]  frameBuffer    要编码的画面所在的 MppBuffer
 * @param[out] encodedPacket  编出来的码流
 * @param[in]  isInputEos     true = 送 EOS 空帧
 * @return true = 成功；false = 失败
 * @note 第 1 步 包装成 MppFrame；第 2 步 encode_put_frame；第 3 步 encode_get_packet，拷出码流
 */
bool MppEncoder::encode(MppBuffer frameBuffer, EncodedPacket& encodedPacket, bool isInputEos) {
    encodedPacket.data.clear();
    encodedPacket.isEos      = false;
    encodedPacket.isKeyFrame = false;

    // 第 1 步 mpp_frame_init：申请一个空的 MppFrame（只是描述，不带像素内存），
    // 再把宽高、stride、格式和画面所在的 buffer 填进去。buffer 不拷贝，编码器直接读它
    MppFrame rawFrame = nullptr;
    MPP_CHECK(mpp_frame_init(&rawFrame), false);
    MppFramePtr framePtr(rawFrame);
    mpp_frame_set_width(rawFrame, config.width);
    mpp_frame_set_height(rawFrame, config.height);
    mpp_frame_set_hor_stride(rawFrame, horStride);
    mpp_frame_set_ver_stride(rawFrame, verStride);
    mpp_frame_set_fmt(rawFrame, MPP_FMT_YUV420SP);
    // EOS 帧：只带"输入结束"标志、没有画面，编码器收到后把最后一包标上 EOS
    mpp_frame_set_eos(rawFrame, isInputEos ? 1 : 0);
    mpp_frame_set_buffer(rawFrame, isInputEos ? nullptr : frameBuffer);

    // 第 2 步 encode_put_frame：把帧送给编码器。它是阻塞的，等编码器硬件用完输入画面才返回
    // （《MPP 开发参考》3.4.1 节"函数的工作模式"）。送完 MppFrame 这个描述就可以释放了
    MPP_CHECK(encoderApi->encode_put_frame(encoderCtx, rawFrame), false);
    framePtr.reset(); // 提前释放 MppFrame 描述（mpp_frame_deinit），不影响 frameBuffer

    // 第 3 步 encode_get_packet：取编好的码流。open 里把输出设成了阻塞，所以会等到这一帧编完。
    // 取到的 MppPacket 归我们，用完要 deinit（交给 packetPtr）
    MppPacket rawPacket = nullptr;
    MPP_CHECK(encoderApi->encode_get_packet(encoderCtx, &rawPacket), false);
    if (!rawPacket) {
        return true; // 没取到包（阻塞模式下正常不会发生），encodedPacket 保持空
    }
    MppPacketPtr packetPtr(rawPacket);
    encodedPacket.isEos           = mpp_packet_get_eos(packetPtr.get());
    const size_t packetLengthBytes = mpp_packet_get_length(packetPtr.get());
    if (packetLengthBytes > 0) {
        // 是不是 I 帧：编码器把它写在包的 meta（附加信息）里，键是 KEY_OUTPUT_INTRA，1 = I 帧
        RK_S32 isIntra = 0;
        if (mpp_packet_has_meta(packetPtr.get())) {
            MppMeta packetMeta = mpp_packet_get_meta(packetPtr.get());
            mpp_meta_get_s32(packetMeta, KEY_OUTPUT_INTRA, &isIntra);
        }
        encodedPacket.isKeyFrame = isIntra != 0;
        // 码流拷到 encodedPacket.data：packetPtr 析构后，MppPacket 里的那块内存会还给编码器，不能再用
        const uint8_t* packetStart = static_cast<const uint8_t*>(mpp_packet_get_pos(packetPtr.get()));
        encodedPacket.data.assign(packetStart, packetStart + packetLengthBytes);
    }
    return true;
}

/**
 * @brief 销毁编码器，释放配置
 * @return 无
 * @note 配置对象和实例是分开申请的，要分别释放
 */
MppEncoder::~MppEncoder() {
    if (encoderCfg) {
        mpp_enc_cfg_deinit(encoderCfg);
    }
    if (encoderCtx) {
        mpp_destroy(encoderCtx);
    }
}
