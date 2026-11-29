#include "sink/http_flv_session.h"

#include "common/log.h"
#include "mux/avc_decoder_config.h"
#include "mux/flv_tag_builder.h"
#include "net/http_server.h"

static const char *const kTag = "HttpFlvSession";

namespace {

bool sendChunk(TcpSocket &clientSocket, const std::vector<uint8_t> &bytes) {
    return sendHttpChunk(clientSocket, bytes.data(), bytes.size());
}

} // namespace

void HttpFlvSession::runUntilDisconnected(TcpSocket &clientSocket, AccessUnitQueue &sessionQueue,
                                          const ParameterSets &parameterSets) {
    // 第 1 步 响应头 + FLV 头 + sequence header（解码器先拿到 SPS/PPS）
    const std::vector<uint8_t> configRecord = buildAvcDecoderConfigurationRecord(parameterSets);
    if (!sendHttpResponseHeader(clientSocket, 200, "video/x-flv", true, 0) ||
        !sendChunk(clientSocket, buildFlvFileHeader(true, false)) ||
        !sendChunk(clientSocket, buildFlvTag(flv_tag_type::kVideo, 0, buildAvcSequenceHeaderTagData(configRecord)))) {
        return;
    }

    // 第 2 步 一帧一个 chunk。新客户端要从关键帧开始，前面的 P 帧丢掉（没有参考帧解不出来）
    bool hasSentKeyFrame = false;
    int64_t firstPtsUs = 0;
    int64_t skippedFrameCount = 0;
    bool isClientConnected = true;
    while (isClientConnected) {
        SharedTimedAccessUnit timedUnitPtr;
        const QueuePopResult popResult = sessionQueue.pop(timedUnitPtr, 1000);
        if (popResult == QueuePopResult::Aborted) {
            break;
        }
        if (popResult == QueuePopResult::Timeout) {
            continue;
        }
        const AccessUnit &accessUnit = timedUnitPtr->accessUnit;
        if (!hasSentKeyFrame) {
            if (!accessUnit.isKeyFrame) {
                ++skippedFrameCount;
                continue;
            }
            hasSentKeyFrame = true;
            firstPtsUs = timedUnitPtr->ptsUs;
            LOGI(kTag, "第一个关键帧，前面跳过 %lld 帧", static_cast<long long>(skippedFrameCount));
        }
        const uint32_t timestampMs = static_cast<uint32_t>((timedUnitPtr->ptsUs - firstPtsUs) / 1000);
        if (accessUnit.isKeyFrame) {
            // 每个关键帧前带一个 onBoardClock，网页拿它算延迟
            const std::vector<uint8_t> scriptData =
                buildBoardClockScriptTagData(timedUnitPtr->boardWallClockMs, timestampMs);
            isClientConnected = sendChunk(clientSocket, buildFlvTag(flv_tag_type::kScriptData, timestampMs, scriptData));
        }
        const std::vector<uint8_t> tagData =
            buildAvcFrameTagData(accessUnit.isKeyFrame, convertAccessUnitToAvcc(accessUnit, true), 0);
        isClientConnected = isClientConnected &&
                            sendChunk(clientSocket, buildFlvTag(flv_tag_type::kVideo, timestampMs, tagData));
        sentFrameCount += isClientConnected ? 1 : 0;
    }
    if (isClientConnected) {
        sendHttpLastChunk(clientSocket); // 服务端主动结束（退出程序）：告诉客户端流正常结束了
    }
    LOGI(kTag, "会话结束：发了 %lld 帧，队列丢了 %lld 帧，%s", static_cast<long long>(sentFrameCount),
         static_cast<long long>(sessionQueue.getDroppedCount()), isClientConnected ? "服务端结束" : "客户端断开");
}
