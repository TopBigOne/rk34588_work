//
// Created by DEV on 2026/12/5.
//

#include "pipeline/encode/encode_stage.h"

#include "common/log.h"
#include <inttypes.h>
#include <vector>
static const char* const kTag = "EncodeStage";

bool EncodeStage::open(const EncoderConfig& config, const char* outputPath) {
    if (!writer.open(outputPath)) {
        return false;
    }
    if (!encoder.open(config)) {
        return false;
    }
    std::vector<uint8_t> header;
    if (!encoder.takeStreamHeader(header)) {
        return false;
    }
    LOGI(kTag, "码流头 %zu 字节", header.size());
    return writer.writeBytes(header);
}

/**
 *  编码一张画面
 * @param picture
 * @return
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
 *  排空编码器
 * @return
 */
bool EncodeStage::drainEncoder() {
    for (int i = 0; i < kDrainTryCount; ++i) {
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
