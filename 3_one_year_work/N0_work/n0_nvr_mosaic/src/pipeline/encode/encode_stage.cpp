//
// Created by DEV on 2026/12/5.
//

#include "pipeline/encode/encode_stage.h"

#include "common/log.h"
#include <vector>

static const char* const kTag = "EncodeStage";

/**
 * @brief 打开输出文件，创建编码器，先写码流头
 * @param[in] config      编码参数
 * @param[in] outputPath  输出路径
 * @return true = 都成功；false = 失败
 * @note 第 1 步 打开文件；第 2 步 创建编码器；第 3 步 取码流头写进文件
 */
bool EncodeStage::open(const EncoderConfig& config, const char* outputPath) {
    // 第 1 步 打开文件（FIFO 时在这里等读的那头）
    if (!writer.open(outputPath)) {
        return false;
    }
    // 第 2 步 创建编码器
    if (!encoder.open(config)) {
        return false;
    }
    // 第 3 步 码流头写在文件最前面：解码器要先读到 SPS/PPS 才知道怎么解后面的帧
    std::vector<uint8_t> streamHeader;
    if (!encoder.takeStreamHeader(streamHeader)) {
        return false;
    }
    LOGI(kTag, "码流头 %zu 字节", streamHeader.size());
    return writer.writeBytes(streamHeader);
}

/**
 * @brief 编码一张画面，把码流追加写进文件
 * @param[in] picture  要编码的画面
 * @return true = 成功；false = 失败
 * @note 编码器这次没吐数据时 encodedPacket.data 是空的，writeBytes 什么都不做
 */
bool EncodeStage::encodePicture(const Nv12Picture& picture) {
    if (!encoder.encode(picture.mppBuf, encodedPacket, false)) {
        return false;
    }
    if (!writer.writeBytes(encodedPacket.data)) {
        return false;
    }
    encodedFrameCount++;
    return true;
}

/**
 * @brief 排空编码器
 * @return true = 拿到 EOS 包或试满次数；false = 失败
 * @note 为什么要循环：送一次 EOS 不一定马上拿到带 EOS 标志的包（推断，没实测过要送几次），所以最多试 kDrainTryCount 次。
 *       试满了只打警告、返回 true：前面的码流都已经写进文件了，不影响结果
 */
bool EncodeStage::drainEncoder() {
    for (int drainTryIndex = 0; drainTryIndex < kDrainTryCount; ++drainTryIndex) {
        // frameBuffer 传 nullptr、isInputEos 传 true：送一个只带 EOS 标志的空帧
        if (!encoder.encode(nullptr, encodedPacket, true)) {
            return false;
        }
        if (!writer.writeBytes(encodedPacket.data)) {
            return false;
        }
        if (encodedPacket.isEos) {
            return true;
        }
    }
    LOGW(kTag, "送了 %d 次 EOS 还没拿到 EOS 包", kDrainTryCount);
    return true;
}
