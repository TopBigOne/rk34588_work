// 手动复制粘贴的信令：offer 打印到 stdout，answer 从 stdin 读。
// answer 两种粘法都认：① 一行 JSON（网页的“复制 JSON”）；② 多行原始 SDP，以一个空行结束（网页的“复制 SDP”）。
// adb shell -t 的终端一行最多约 4095 个字符（推断：Linux 终端规范模式的行缓冲大小），JSON 太长时用 ②
#pragma once

#include "webrtc/sdp_text.h"

class StdinSignaling {
public:
    void printLocalOffer(const SessionDescriptionText &localOffer);
    bool readRemoteAnswer(SessionDescriptionText &remoteAnswer);
};
