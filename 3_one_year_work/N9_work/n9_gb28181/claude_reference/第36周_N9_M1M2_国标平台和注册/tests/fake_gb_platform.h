#pragma once
// Mac 测试用的假平台：本机 UDP 上扮演 WVP 的 SIP 部分。
// 自动处理：REGISTER（401 → 校验 Digest → 200 / 403）、心跳 MESSAGE（按开关回 200 或不回）。
// 其他收到的报文放进 inbox，测试代码自己取。

#include <deque>
#include <functional>
#include <map>
#include <string>

#include "common/text_utils.h"
#include "common/time_utils.h"
#include "gb28181/manscdp_xml.h"
#include "sip/sip_digest_auth.h"
#include "sip/sip_message.h"
#include "sip/sip_udp_transport.h"

class FakeGbPlatform {
public:
    std::string platformId = "34020000002000000001";
    std::string domain = "3402000000";
    std::string expectedPassword = "12345678";
    bool shouldUseQopAuth = true;
    bool shouldAnswerKeepalive = true;

    int registerRequestCount = 0;   // 收到的 REGISTER 总数（含注销）
    int challengeSentCount = 0;     // 回了几次 401
    int registerOkCount = 0;        // Expires > 0 的 200
    int unregisterOkCount = 0;      // Expires = 0 的 200
    int authRejectedCount = 0;      // 回了几次 403
    int keepaliveReceivedCount = 0;
    std::string lastAuthorizationValue;

    std::string deviceIp;
    int devicePort = 0;
    std::deque<SipMessage> inbox;

    bool open(int localPort) { return transport.bindLocalPort(localPort); }
    int getLocalPort() const { return transport.getLocalPort(); }

    // 收一次（最多 timeoutMs），自动处理能处理的
    void pumpOnce(int timeoutMs) {
        std::string text;
        std::string senderIp;
        int senderPort = 0;
        if (!transport.receive(timeoutMs, text, senderIp, senderPort)) {
            return;
        }
        SipMessage message;
        if (!parseSipMessage(text, message)) {
            std::printf("  假平台：收到解析不了的报文\n");
            return;
        }
        deviceIp = senderIp;
        devicePort = senderPort;
        if (message.isRequest && message.method == "REGISTER") {
            handleRegister(message);
            return;
        }
        if (message.isRequest && message.method == "MESSAGE" &&
            getXmlElementText(message.body, "CmdType") == "Keepalive") {
            ++keepaliveReceivedCount;
            if (shouldAnswerKeepalive) {
                reply(message, 200, "OK");
            }
            return;
        }
        inbox.push_back(message);
    }

    // 一直收，直到 condition 成立或超时；返回 condition 最后的结果
    bool pumpUntil(const std::function<bool()> &condition, int timeoutMs) {
        const int64_t deadlineUs = getSteadyTimeUs() + timeoutMs * 1000LL;
        while (!condition()) {
            if (getSteadyTimeUs() >= deadlineUs) {
                return false;
            }
            pumpOnce(20);
        }
        return true;
    }

    // 从 inbox 里取第一条满足 predicate 的，最多等 timeoutMs
    bool takeFromInbox(const std::function<bool(const SipMessage &)> &predicate, int timeoutMs, SipMessage &output) {
        auto findMatch = [&]() {
            for (auto iterator = inbox.begin(); iterator != inbox.end(); ++iterator) {
                if (predicate(*iterator)) {
                    output = *iterator;
                    inbox.erase(iterator);
                    return true;
                }
            }
            return false;
        };
        return pumpUntil(findMatch, timeoutMs);
    }

    void reply(const SipMessage &request, int statusCode, const std::string &reasonPhrase,
               const std::map<std::string, std::string> &extraHeaders = {}) {
        SipMessage response = buildSipResponse(request, statusCode, reasonPhrase);
        if (getHeaderParameter(response.getHeader("To"), "tag").empty()) {
            response.setHeader("To", response.getHeader("To") + ";tag=" + platformTag);
        }
        for (const auto &[name, value] : extraHeaders) {
            response.addHeader(name, value);
        }
        sendToDevice(response);
    }

    void sendToDevice(const SipMessage &message) {
        transport.sendTo(deviceIp, devicePort, serializeSipMessage(message));
    }

private:
    void handleRegister(const SipMessage &request) {
        ++registerRequestCount;
        int expiresSeconds = 0;
        parseIntText(request.getHeader("Expires"), expiresSeconds);
        const std::string authorizationValue = request.getHeader("Authorization");
        if (authorizationValue.empty()) {
            currentNonce = makeRandomHexText(32);
            std::string challengeValue = "Digest realm=\"" + domain + "\", nonce=\"" + currentNonce + "\"";
            if (shouldUseQopAuth) {
                challengeValue += ", qop=\"auth\", opaque=\"" + makeRandomHexText(8) + "\"";
            }
            challengeValue += ", algorithm=MD5";
            ++challengeSentCount;
            reply(request, 401, "Unauthorized", {{"WWW-Authenticate", challengeValue}});
            return;
        }
        lastAuthorizationValue = authorizationValue;
        // 按 RFC 2617 自己重算一遍；用的是被测的 computeDigestResponse，算法本身另有 RFC 例子做对照
        std::map<std::string, std::string> parameters = parseDigestParameters(authorizationValue);
        DigestChallenge challenge;
        challenge.realm = domain;
        challenge.nonce = currentNonce;
        challenge.qop = shouldUseQopAuth ? "auth" : "";
        const std::string expectedResponse =
            computeDigestResponse(challenge, "REGISTER", parameters["uri"], parameters["username"], expectedPassword,
                                  parameters["cnonce"], parameters["nc"]);
        const bool isUriSameAsRequestUri = parameters["uri"] == request.requestUri;
        if (parameters["nonce"] != currentNonce || parameters["response"] != expectedResponse || !isUriSameAsRequestUri) {
            ++authRejectedCount;
            reply(request, 403, "Forbidden");
            return;
        }
        if (expiresSeconds == 0) {
            ++unregisterOkCount;
        } else {
            ++registerOkCount;
        }
        reply(request, 200, "OK", {{"Expires", std::to_string(expiresSeconds)}});
    }

    SipUdpTransport transport;
    std::string currentNonce;
    std::string platformTag = makeRandomHexText(8);
};
