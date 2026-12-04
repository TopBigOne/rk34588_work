#include "webrtc/stdin_signaling.h"

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "common/log.h"

static const char *kTag = "StdinSignaling";

void StdinSignaling::printLocalOffer(const SessionDescriptionText &localOffer) {
    std::printf("\n========== 板子的 offer（整行复制，粘到网页“粘贴 offer”框里）==========\n");
    std::printf("%s\n", convertDescriptionToJsonLine(localOffer).c_str());
    std::printf("========== offer 结束（%d 个 candidate）==========\n\n", countSdpCandidateLines(localOffer.sdp));
    std::printf("把网页生成的 answer 粘到这里：一行 JSON 直接回车；多行 SDP 粘完再按一次回车（空行结束）\n");
    std::fflush(stdout);
}

bool StdinSignaling::readRemoteAnswer(SessionDescriptionText &remoteAnswer) {
    std::vector<std::string> sdpLines;
    std::string line;
    while (std::getline(std::cin, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (sdpLines.empty() && line.empty()) {
            continue; // 开头的空行跳过
        }
        if (sdpLines.empty() && line[0] == '{') {
            if (parseDescriptionFromJsonLine(line, remoteAnswer)) {
                return true;
            }
            LOGE(kTag, "JSON 解析失败（长度 %zu）：可能被终端截断了，改粘多行 SDP 试试", line.size());
            continue;
        }
        if (line.empty()) {
            break;
        }
        sdpLines.push_back(line);
    }
    if (sdpLines.empty() || sdpLines[0].rfind("v=0", 0) != 0) {
        LOGE(kTag, "没读到以 v=0 开头的 SDP");
        return false;
    }
    remoteAnswer.type = "answer";
    remoteAnswer.sdp = normalizeSdpLineEndings(sdpLines);
    return true;
}
