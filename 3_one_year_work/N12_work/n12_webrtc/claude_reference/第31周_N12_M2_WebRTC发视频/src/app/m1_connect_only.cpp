#include "app/m1_connect_only.h"

#include <memory>

#include "app/app_config.h"
#include "common/log.h"
#include "common/stop_signal.h"
#include "common/time_utils.h"
#include "webrtc/peer_session.h"
#include "webrtc/stdin_signaling.h"
#include "webrtc/websocket_signaling.h"

static const char *kTag = "M1";

int runM1ConnectOnly(const std::string &signalingMode, int keepSeconds) {
    LOGI(kTag, "===== M1：信令 + 连通（%s）=====", signalingMode.c_str());
    if (signalingMode != "stdin" && signalingMode != "ws") {
        LOGE(kTag, "信令方式只能是 stdin 或 ws");
        return 1;
    }

    // 第 1 步 WebSocket 方式：先起信令服务，等网页连上再建 PeerConnection（每个网页一个新的会话）
    WebSocketSignalingServer signalingServer;
    std::shared_ptr<SignalingConnection> connectionPtr;
    if (signalingMode == "ws") {
        if (!signalingServer.start(kSignalingPort)) {
            return 1;
        }
        LOGI(kTag, "Mac 上打开 http://localhost:8081/webrtc_viewer.html 点“连接”");
        while (!connectionPtr && !isStopRequested()) {
            connectionPtr = signalingServer.waitForNewConnection(500);
        }
        if (!connectionPtr) {
            return 0;
        }
    }

    // 第 2 步 建 PeerConnection、加 DataChannel、生成 offer、等收集完
    PeerSession session("M1Peer");
    if (!session.open(makeLanRtcConfig()) || !session.addEchoDataChannel("m1") ||
        !session.createOfferAndWaitForGathering(kIceGatheringTimeoutMs)) {
        return 1;
    }
    const SessionDescriptionText localOffer = session.getLocalOffer();

    // 第 3 步 交换 SDP
    SessionDescriptionText remoteAnswer;
    bool hasAnswer = false;
    if (signalingMode == "stdin") {
        StdinSignaling stdinSignaling;
        stdinSignaling.printLocalOffer(localOffer);
        hasAnswer = stdinSignaling.readRemoteAnswer(remoteAnswer);
    } else {
        hasAnswer = exchangeOfferForAnswer(*connectionPtr, localOffer, remoteAnswer, kAnswerTimeoutMs);
    }
    if (!hasAnswer || !session.applyRemoteAnswer(remoteAnswer)) {
        return 1;
    }

    // 第 4 步 等 ICE + DTLS
    const int64_t connectStartUs = getSteadyTimeUs();
    if (!session.waitUntilConnected(kConnectTimeoutMs)) {
        LOGE(kTag, "%d ms 内没连上。检查：板子和 Mac 在同一个局域网吗？Mac 能 ping 通板子吗？", kConnectTimeoutMs);
        return 1;
    }
    LOGI(kTag, "connected：设置 answer 后 %.1f ms，%s", static_cast<double>(getSteadyTimeUs() - connectStartUs) / 1000.0,
         session.describeSelectedCandidatePair().c_str());

    // 第 5 步 保持连接，DataChannel 回应 ping；网页关掉时状态会变成 disconnected / closed
    const int64_t keepStartUs = getSteadyTimeUs();
    while (!isStopRequested() && !session.hasEnded() &&
           (keepSeconds <= 0 || getSteadyTimeUs() - keepStartUs < int64_t{keepSeconds} * 1000000)) {
        sleepForUs(100 * 1000);
    }
    LOGI(kTag, "结束");
    return 0;
}
