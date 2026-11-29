#include "app/m0_libdatachannel_smoke.h"

#include <cstdio>

#include <rtc/rtc.hpp>

#include "app/app_config.h"
#include "common/log.h"
#include "common/time_utils.h"
#include "webrtc/peer_session.h"

static const char *kTag = "M0";

int runM0LibdatachannelSmoke() {
    LOGI(kTag, "===== M0：libdatachannel %s 冒烟测试 =====", RTC_VERSION);
    PeerSession session("M0Peer");
    if (!session.open(makeLanRtcConfig()) || !session.addEchoDataChannel("m0")) {
        return 1;
    }
    const int64_t startUs = getSteadyTimeUs();
    if (!session.createOfferAndWaitForGathering(kIceGatheringTimeoutMs)) {
        return 1;
    }
    const SessionDescriptionText localOffer = session.getLocalOffer();
    LOGI(kTag, "收集 candidate 用了 %.1f ms，offer %zu 字节，%d 个 candidate",
         static_cast<double>(getSteadyTimeUs() - startUs) / 1000.0, localOffer.sdp.size(),
         countSdpCandidateLines(localOffer.sdp));
    std::printf("%s", localOffer.sdp.c_str());
    std::fflush(stdout);
    // 验收：以 v=0 开头，至少有一个 candidate（有网线时应该有 eth0 的局域网地址；只有 lo 时可能是 0 个，推断）
    const bool isValidOffer = localOffer.sdp.rfind("v=0", 0) == 0 && localOffer.type == "offer";
    if (!isValidOffer) {
        LOGE(kTag, "offer 格式不对");
        return 1;
    }
    if (countSdpCandidateLines(localOffer.sdp) == 0) {
        LOGW(kTag, "一个 candidate 都没有：板子还没有网卡地址（ip -4 addr 看看 eth0）");
    }
    return 0;
}
