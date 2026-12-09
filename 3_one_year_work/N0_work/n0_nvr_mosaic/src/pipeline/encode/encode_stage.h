//
// Created by DEV on 2026/12/5.
//

#pragma once
#include "common/nv12_picture.h"
#include "encoder/mpp_encoder.h"
#include "sink/stream_file_writer.h"
#include <cstdint> // int64_t

/**
 * 编码段：NV12 大图 → MPP 编码 → 码流写进文件（M3）或 FIFO（M4、M5 上屏）。
 * 把 MppEncoder 和 StreamFileWriter 组合起来：先写码流头，再一帧一帧写，最后排空编码器
 */
class EncodeStage {
public:
    /**
     * @brief 打开输出文件，创建编码器，先把码流头写进文件
     * @param[in] config      编码参数（宽高、stride 要和送进来的大图一致）
     * @param[in] outputPath  输出路径，普通文件或 FIFO
     * @return true = 都成功；false = 失败（已打印原因）
     * @note 先打开文件再创建编码器：outputPath 是 FIFO 时，fopen 会一直等到读的那头（gst）打开
     */
    bool open(const EncoderConfig& config, const char* outputPath);

    /**
     * @brief 编码一张画面，把码流追加写进文件
     * @param[in] picture  要编码的 NV12 画面，排布要和 open 时的参数一致
     * @return true = 成功；false = 编码或写文件失败（已打印原因）
     * @note 返回时这张画面已经编完，buffer 可以马上拿去拼下一张
     */
    bool encodePicture(const Nv12Picture& picture);

    /**
     * @brief 排空编码器：送 EOS 空帧，把剩下的码流都取出来写进文件，直到拿到带 EOS 标志的包
     * @return true = 拿到 EOS 包，或者试满 kDrainTryCount 次（只打警告）；false = 编码或写文件失败
     * @note 所有画面都 encodePicture 完以后调用一次
     */
    bool drainEncoder();

    /**
     * @brief 一共编了几帧画面（不算排空时送的 EOS 空帧）
     * @return 帧数
     * @note 用来验收
     */
    int getEncodedFrameCount() const {
        return encodedFrameCount;
    }

    /**
     * @brief 一共往文件里写了多少字节（含码流头）
     * @return 字节数
     * @note 用来验收：和 ls -l 看到的文件大小比
     */
    int64_t getWrittenBytes() const {
        return writer.getWrittenBytes();
    }

private:
    static constexpr int kDrainTryCount = 30; // 排空时最多送几次 EOS 空帧
    StreamFileWriter writer; // 码流写到哪
    MppEncoder encoder; // MPP 硬件编码器
    EncodedPacket encodedPacket; // 每次编出来的码流放这里；做成成员是为了复用 vector 的内存，不用每帧重新申请
    int encodedFrameCount = 0; // 编了几帧
};
