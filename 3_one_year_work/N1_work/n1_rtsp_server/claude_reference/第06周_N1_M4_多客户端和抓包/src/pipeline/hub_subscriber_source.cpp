#include "pipeline/hub_subscriber_source.h"

HubSubscriberSource::HubSubscriberSource(StreamHub &requestedHub) : hub(requestedHub) {}

HubSubscriberSource::~HubSubscriberSource() {
    if (queuePtr) {
        hub.unsubscribe(queuePtr);
    }
}

VideoCodec HubSubscriberSource::getCodec() const {
    return hub.getSource().getCodec();
}

const ParameterSets &HubSubscriberSource::getParameterSets() const {
    return hub.getSource().getParameterSets();
}

bool HubSubscriberSource::isLiveSource() const {
    return true;
}

std::shared_ptr<ClientFrameQueue> HubSubscriberSource::subscribeIfNeeded() {
    std::lock_guard<std::mutex> queuePtrLock(queuePtrMutex);
    if (!queuePtr && !isInterrupted) {
        queuePtr = hub.subscribe();
    }
    return queuePtr;
}

void HubSubscriberSource::requestKeyFrame() {
    if (subscribeIfNeeded()) {
        hub.requestKeyFrame();
    }
}

void HubSubscriberSource::interruptRead() {
    // 发送线程 stop 时调：唤醒阻塞在 popWait 的发送线程；还没订阅的话以后也不再订阅
    std::lock_guard<std::mutex> queuePtrLock(queuePtrMutex);
    isInterrupted = true;
    if (queuePtr) {
        queuePtr->abort();
    }
}

SourceReadResult HubSubscriberSource::readNextAccessUnit(AccessUnit &outputUnit) {
    const std::shared_ptr<ClientFrameQueue> subscribedQueuePtr = subscribeIfNeeded();
    if (!subscribedQueuePtr) {
        return SourceReadResult::EndOfStream;
    }
    std::shared_ptr<const AccessUnit> accessUnitPtr;
    if (!subscribedQueuePtr->popWait(accessUnitPtr)) {
        return SourceReadResult::EndOfStream;
    }
    // 拷贝一份交给发送线程：共享的那份是只读的，各客户端都在用
    outputUnit = *accessUnitPtr;
    return SourceReadResult::Ok;
}
