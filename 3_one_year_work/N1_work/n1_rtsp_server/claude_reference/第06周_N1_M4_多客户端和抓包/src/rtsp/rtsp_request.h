#pragma once

#include <cstddef>
#include <map>
#include <string>

// N1 支持的 RTSP 方法；其他的都是 Unknown，回 501
enum class RtspMethod { Options, Describe, Setup, Play, Teardown, Unknown };

// 解析好的一个 RTSP 请求
struct RtspRequest {
    RtspMethod method = RtspMethod::Unknown;
    std::string methodText;                     // 请求行里方法的原文，例如 "OPTIONS"；Unknown 时打日志用
    std::string url;                            // 例如 "rtsp://localhost:8554/aaa.264"
    std::string version;                        // "RTSP/1.0"
    int cseq = -1;                              // CSeq 头的值；没有 CSeq 头时是 -1
    std::map<std::string, std::string> headers; // 头名统一转小写，值去掉两边空格
    std::string body;                           // 有 Content-Length 时的正文（N1 的客户端一般不带）

    /**
     * @brief 找一个头的值
     * @param[in] lowerCaseName 小写的头名，例如 "transport"
     * @return 头的值；没有这个头返回空串
     */
    std::string findHeader(const std::string &lowerCaseName) const;
};

// 解析结果：一次 recv 不一定收到一个完整请求（TCP 是字节流，没有“消息”的边界）
enum class RequestParseResult { Complete, NeedMoreData, Malformed };

/**
 * @brief 从已收到的文本开头解析一个完整请求
 * @param[in]  receivedText   已经收到、还没处理的字节
 * @param[out] outputRequest  Complete 时填好的请求
 * @param[out] consumedBytes  Complete 时这个请求占了多少字节（头 + 空行 + 正文），调用方从 receivedText 里删掉
 * @return Complete = 解析出一个；NeedMoreData = 还没收到空行 \r\n\r\n（或正文没收全），继续 recv；
 *         Malformed = 请求行不是“方法 URL 版本”三段，或头太长（超过 8 KB 还没有空行）
 * @note 请求格式：请求行 \r\n，每个头一行 \r\n，空行 \r\n，然后是 Content-Length 字节的正文
 */
RequestParseResult parseRtspRequest(const std::string &receivedText, RtspRequest &outputRequest,
                                    size_t &consumedBytes);

/**
 * @brief 方法枚举 → 文本
 * @param[in] method 方法
 * @return 例如 "OPTIONS"；Unknown 返回 "UNKNOWN"
 */
const char *getRtspMethodName(RtspMethod method);
