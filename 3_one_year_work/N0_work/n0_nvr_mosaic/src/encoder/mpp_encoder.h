//
// Created by DEV on 2026/11/26.
//

#pragma once

#include "common/mpp_utils.h"
#include <cstdint> // uint8_t
#include <rockchip/rk_mpi.h>
#include <vector>

/** 编码参数 */
struct EncoderConfig {
    int width                = 1920; // 画面宽，单位像素
    int height               = 1080; // 画面高，单位像素
    int horStride            = 0; // 输入 buffer 一行占多少字节；0 = 按 ALIGN(width, 16) 算
    int verStride            = 0; // 输入 buffer 的 Y 平面占多少行；0 = 按 ALIGN(height, 16) 算
    MppCodingType codingType = MPP_VIDEO_CodingAVC; // MPP_VIDEO_CodingAVC = H.264，MPP_VIDEO_CodingHEVC = H.265
    MppEncRcMode rcMode      = MPP_ENC_RC_MODE_CBR; // 码率控制：CBR = 固定码率
    int bps                  = 4 * 1000 * 1000; // 目标码率，单位 bit/s
    int fps                  = 30; // 帧率
    int gop                  = 60; // 每隔多少帧一个 I 帧
};

/** 编码器吐出来的一包码流（已经拷到我们自己的内存里） */
struct EncodedPacket {
    std::vector<uint8_t> data; // 码流字节，带 00 00 00 01 起始码；编码器这次没吐数据时是空的
    bool isKeyFrame = false; // true = 这包是 I 帧（关键帧），从它开始可以单独解码
    bool isEos      = false; // true = 这是最后一包，编码器已经把所有帧都吐完了
};

/**
 * MPP 硬件编码器（NV12 → H.264 / H.265）：送一帧，取一包码流。
 * 送帧和取包都阻塞，一次 encode 调用就是"送一帧 + 等它编完 + 取回码流"
 */
class MppEncoder {
public:
    MppEncoder() = default;

    // 禁止拷贝：MppCtx 只能被一个对象拥有，拷贝后两个对象析构时会 mpp_destroy 两次
    MppEncoder(const MppEncoder&)            = delete;
    MppEncoder& operator=(const MppEncoder&) = delete;

    /**
     * @brief 销毁编码器（mpp_destroy），释放配置
     * @return 无
     * @note 编码器申请的输出 buffer 由 MPP 自己释放
     */
    ~MppEncoder();

    /**
     * @brief 创建并配置编码器：mpp_create → 输出改成阻塞 → mpp_init → 设置输入格式、码率、编码格式 → 每个 IDR 前带码流头
     * @param[in] requestedConfig  编码参数
     * @return true = 成功；false = 失败（已打印是哪个 MPP 调用失败）
     * @note 只能调用一次。失败时已经创建的 MppCtx 等由析构函数释放
     */
    bool open(const EncoderConfig& requestedConfig);

    /**
     * @brief 取走码流头（H.264：SPS + PPS；H.265：VPS + SPS + PPS），拷进 streamHeader
     * @param[out] streamHeader  码流头的字节，带 00 00 00 01 起始码；成功时是几十到一百多字节
     * @return true = 成功；false = 失败（已打印原因）
     * @note 必须在 open 之后调用。有副作用：编码器会记下"头已被取走"，第 1 个 IDR 帧就不再带头（所以叫 take）。
     *       写码流文件时先写它，解码器才知道宽高等参数
     */
    bool takeStreamHeader(std::vector<uint8_t>& streamHeader);

    /**
     * @brief 编一帧：送进编码器，等它编完，把码流拷进 encodedPacket
     * @param[in]  frameBuffer    要编码的 NV12 画面所在的 MppBuffer，排布要和 open 时设的宽高、stride 一致；
     *                            isInputEos 为 true 时不用，传 nullptr
     * @param[out] encodedPacket  编出来的码流；先清空再填
     * @param[in]  isInputEos     true = 没有画面了，送一个只带 EOS 标志的空帧，让编码器吐出最后一包（带 isEos）
     * @return true = 成功；false = 失败（已打印原因）
     * @note 零拷贝：编码器直接读 frameBuffer（DMA 内存），不拷贝画面。
     *       函数返回时这一帧已经编完，frameBuffer 可以马上拿去画下一帧
     */
    bool encode(MppBuffer frameBuffer, EncodedPacket& encodedPacket, bool isInputEos);

private:
    MppCtx encoderCtx    = nullptr; // 编码器实例的句柄，mpp_create 给的
    MppApi* encoderApi   = nullptr; // 编码器的函数表（encode_put_frame、encode_get_packet、control 等）
    MppEncCfg encoderCfg = nullptr; // 编码器配置对象，mpp_enc_cfg_init 申请，析构时 deinit
    EncoderConfig config; // open 时传进来的参数，encode 时设置帧的宽高要用
    int horStride = 0; // 实际用的 hor_stride（config.horStride 为 0 时算出来的）
    int verStride = 0; // 实际用的 ver_stride
};
