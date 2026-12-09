#pragma once

#include <memory>
#include <mutex>

#include "pipeline/client_frame_queue.h"
#include "pipeline/stream_hub.h"
#include "source/access_unit_source.h"

/**
 * 把“StreamHub 的一个订阅者队列”包装成 AccessUnitSource，这样 StreamSender 一行不用改：
 * M3 是 StreamSender 直接读源，M4 是 StreamSender 读自己的队列，源线程在 hub 里。
 *
 * 第一次读（发送线程启动、PLAY 之后）时才订阅，析构时退订。
 * 对发送端来说它是“实时源”：不节流（hub 已经节流了），时间戳按 captureTimeUs 算。
 */
class HubSubscriberSource : public AccessUnitSource {
public:
    explicit HubSubscriberSource(StreamHub &requestedHub);
    ~HubSubscriberSource() override;
    HubSubscriberSource(const HubSubscriberSource &) = delete;
    HubSubscriberSource &operator=(const HubSubscriberSource &) = delete;

    VideoCodec getCodec() const override;
    const ParameterSets &getParameterSets() const override;
    bool isLiveSource() const override;
    SourceReadResult readNextAccessUnit(AccessUnit &outputUnit) override;
    void requestKeyFrame() override;
    void interruptRead() override;

private:
    /**
     * @brief 还没订阅就订阅
     * @return 订阅者队列；已经 interruptRead 过返回空
     */
    std::shared_ptr<ClientFrameQueue> subscribeIfNeeded();

    StreamHub &hub;
    // 发送线程里订阅（requestKeyFrame / readNextAccessUnit），会话线程里 interruptRead，所以加锁
    std::mutex queuePtrMutex;
    std::shared_ptr<ClientFrameQueue> queuePtr;
    bool isInterrupted = false;
};
