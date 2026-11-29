#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "gb28181/gb_device_config.h"
#include "gb28181/sdp_offer.h"
#include "pipeline/media_push_session.h"
#include "sip/sip_digest_auth.h"
#include "sip/sip_message.h"
#include "sip/sip_udp_transport.h"

enum class RegisterState { Unregistered, WaitingChallenge, WaitingAuthorizedReply, Registered };

const char *getRegisterStateName(RegisterState state);

// 点播时怎么拿码流源：每次收到 ACK 调一次，返回 nullptr = 拿不到
using AccessUnitSourceFactory = std::function<std::unique_ptr<AccessUnitSource>()>;

// 单线程：start / runOnce / stop 都在同一个线程（主线程）调；推流在 MediaPushSession 自己的线程里
class GbDeviceSession {
public:
    explicit GbDeviceSession(const GbDeviceConfig &requestedConfig);

    bool start();                       // 绑端口、发第一个 REGISTER
    void runOnce(int receiveTimeoutMs); // 收一次 + 处理定时任务；主循环反复调
    void stop();                        // 停推流、发 Expires: 0 注销（最多等 3 秒），关端口
    void setSourceFactory(AccessUnitSourceFactory requestedSourceFactory) { sourceFactory = std::move(requestedSourceFactory); }

    RegisterState getRegisterState() const { return registerState; }
    bool isAuthFailed() const { return hasAuthFailed; }
    int getRegisterSuccessCount() const { return registerSuccessCount; }
    int getKeepaliveOkCount() const { return keepaliveOkCount; }
    const std::string &getLocalIp() const { return localIp; }
    bool isPushing() const { return pushSessionPtr != nullptr; }
    int getPushStartCount() const { return pushStartCount; }
    int getLocalSipPort() const { return transport.getLocalPort(); }

private:
    void sendRegister(bool shouldAttachAuthorization, int expiresSeconds);
    void sendKeepalive();
    void startNewRegistration(const char *reason); // 换新的 Call-ID，马上从头注册
    void scheduleRegisterRetry(const char *reason);
    void checkTimers();

    void handleReceivedText(const std::string &text, const std::string &senderIp, int senderPort);
    void handleResponse(const SipMessage &response);
    void handleRegisterResponse(const SipMessage &response);
    void handleMessageResponse(const SipMessage &response);
    void handleRequest(const SipMessage &request, const std::string &senderIp, int senderPort);
    void handleMessageRequest(const SipMessage &request, const std::string &senderIp, int senderPort);
    void handleInvite(const SipMessage &request, const std::string &senderIp, int senderPort);
    void handleAck(const SipMessage &request);
    void handleBye(const SipMessage &request, const std::string &senderIp, int senderPort);
    void sendQueryResponse(const std::string &responseXml);
    void startPush();
    void stopPushAndClearDialog(const char *reason);

    SipMessage buildRequestToPlatform(const std::string &method, const std::string &callId, const std::string &fromTag,
                                      int cseqNumber) const;
    std::string buildViaValue() const;
    std::string buildContactValue() const;
    std::string getPlatformUri() const;
    std::string makeCallId() const;
    void sendToPlatform(const SipMessage &message);
    void sendToAddress(const SipMessage &message, const std::string &remoteIp, int remotePort);
    void logSipText(const char *direction, const std::string &text) const;

    GbDeviceConfig config;
    SipUdpTransport transport;
    std::string localIp;

    RegisterState registerState = RegisterState::Unregistered;
    bool hasAuthFailed = false;
    bool isUnregistering = false;
    bool hasUnregisterFinished = false;
    int registerSuccessCount = 0;

    // 注册事务：同一次注册（含续约）用同一个 Call-ID、From tag，CSeq 递增（RFC 3261 10.2）
    std::string registerCallId;
    std::string registerFromTag;
    int registerCSeq = 0;
    int registerExpiresSecondsInFlight = 0;
    int64_t registerRequestSentUs = 0;
    DigestChallenge lastChallenge; // 最近一次 401 / 407 里的
    bool isProxyChallenge = false; // 407 时回 Proxy-Authorization
    int64_t nextRegisterAttemptUs = 0;     // 0 = 没排
    int64_t registrationExpireAtUs = 0;    // 0 = 没注册上；在这之前都算"在线"，续约期间也照样发心跳
    int64_t registrationRefreshAtUs = 0;   // 到 Expires 的 2/3 时续约

    // 心跳：每条 MESSAGE 一个新 Call-ID，按 Call-ID 对上回复
    int messageCSeq = 0;
    int keepaliveSn = 0;
    int64_t nextKeepaliveUs = 0;
    std::string pendingKeepaliveCallId; // 空 = 上一条已经回了
    int keepaliveMissCount = 0;
    int keepaliveOkCount = 0;

    // 点播（本阶段同时最多 1 路）：INVITE 回 200 后等 ACK，ACK 后推流，BYE 停
    struct InviteDialog {
        std::string callId;
        SdpOffer offer;
        std::string okResponseText;  // 重复的 INVITE、ACK 没来时重发这一份（RFC 3261 13.3.1.4）
        std::string remoteIp;
        int remotePort = 0;
        bool isAcked = false;
        int64_t answeredAtUs = 0;
        int64_t nextOkResendAtUs = 0;
        int okResendIntervalMs = 500; // T1 起翻倍，最多 4 秒（T2）
    };
    bool hasDialog = false;
    InviteDialog dialog;
    AccessUnitSourceFactory sourceFactory;
    std::unique_ptr<MediaPushSession> pushSessionPtr;
    int pushStartCount = 0;
};
