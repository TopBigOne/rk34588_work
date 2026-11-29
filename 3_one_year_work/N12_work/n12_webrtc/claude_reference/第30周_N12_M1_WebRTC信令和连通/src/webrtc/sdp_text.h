// SDP 和单行 JSON 互转：{"type":"offer","sdp":"v=0\r\n..."}，和浏览器 RTCSessionDescription.toJSON() 的格式一样。
// 不依赖 libdatachannel，Mac 上能单测。只实现信令要用的那一点 JSON：顶层对象里取字符串字段
#pragma once

#include <string>
#include <vector>

struct SessionDescriptionText {
    std::string type; // "offer" / "answer"
    std::string sdp;
};

std::string escapeJsonString(const std::string &text);

// 在一个 JSON 对象文本里找 "fieldName": "..."，把值反转义后放进 outputValue。找不到或格式不对返回 false
bool findJsonStringField(const std::string &jsonText, const std::string &fieldName, std::string &outputValue);

std::string convertDescriptionToJsonLine(const SessionDescriptionText &description);
bool parseDescriptionFromJsonLine(const std::string &jsonLine, SessionDescriptionText &outputDescription);

// 粘贴进来的若干行原始 SDP（换行可能是 \n 也可能是 \r\n）→ 统一成每行以 \r\n 结尾（RFC 4566 要求）
std::string normalizeSdpLineEndings(const std::vector<std::string> &sdpLines);

// SDP 里 a=candidate 行的个数，打印日志用
int countSdpCandidateLines(const std::string &sdp);
