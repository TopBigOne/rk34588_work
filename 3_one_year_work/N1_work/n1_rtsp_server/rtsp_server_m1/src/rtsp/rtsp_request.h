//
// Created by DEV on 2026/12/15.
//
// RTSP 请求的解析（RFC 2326 第 6 节“Request”）。
//
// 一个 RTSP 请求是纯文本，格式和 HTTP/1.1 几乎一样，每行以 \r\n 结尾，头部分以一个空行结束：
//
//   SETUP rtsp://127.0.0.1:8554/aaa.264/track0 RTSP/1.0\r\n      ← 请求行：方法 空格 URL 空格 版本
//   CSeq: 3\r\n                                                  ← 头：名字: 值
//   Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n
//   \r\n                                                         ← 空行：头部分结束
//   （有 Content-Length 头时，后面还跟着这么多字节的正文；客户端发的请求一般没有正文）
//
#pragma once
#include <cstddef>
#include <map>
#include <string>
/**
 * RTSP 支持的方法（RFC 2326 第 10 节）。本工程只实现客户端播放一路流必需的 5 个：
 * - Options：问服务端支持哪些方法（第 10.1 节）
 * - Describe：要这路流的描述，服务端回 SDP（第 10.2 节）
 * - Setup：商量这路流怎么传（TCP interleaved 还是 UDP、通道号），服务端分配 Session（第 10.4 节）
 * - Play：开始发数据（第 10.5 节）
 * - Teardown：结束会话，停止发数据（第 10.7 节）
 * - Unknown：其他方法（PAUSE、GET_PARAMETER 等），rtsp_session 回 501 Not Implemented
 */
enum class RtspMethod { Options, Describe, Setup, Play, Teardown, Unknown };


/**
 * 解析出来的一个 RTSP 请求
 */
struct RtspRequest {
    RtspMethod method = RtspMethod::Unknown; // 方法转成的枚举，switch 用
    std::string methodText;                  // 方法原文，例如 "SETUP"，打日志、回 Unknown 时用
    std::string url;     // 请求行里的 URL，例如 rtsp://127.0.0.1:8554/aaa.264/track0（SETUP 时带上 SDP 里 a=control 的后缀）
    std::string version; // 协议版本，必须以 "RTSP/" 开头，本工程只见过 "RTSP/1.0"
    // CSeq 头的值（RFC 2326 第 12.17 节）：请求序号，客户端每发一个请求 +1，
    // 服务端回复时必须原样带回，客户端靠它把回复和请求对上。-1 = 请求里没有 CSeq 或读不出数字
    int cseq = -1;
    // 所有头：键是**转成小写的**头名字（RTSP 头名字不区分大小写，CSeq 和 cseq 是同一个），值去掉了两边空格
    std::map<std::string, std::string> headers;
    std::string body; // 正文，长度由 Content-Length 头决定；没有 Content-Length 时为空

    /**
     * @brief 按名字查一个头的值
     * @param[in] lowerCaseName 头名字，必须是小写（headers 里存的就是小写），例如 "transport"
     * @return 头的值；没有这个头时返回空字符串
     * @note 返回的是拷贝，调用方可以随便改
     */
    std::string findHeader(const std::string &lowerCaseName) const;
};

/**
 * 解析结果。TCP 是字节流，没有“消息”的边界：一次 recv 可能只收到半个请求，
 * 也可能收到一个半请求，所以解析要能说“还不够”
 * - Complete：开头是一个完整的请求，已经解析好
 * - NeedMoreData：还没收到空行（或正文没收全），等下一次 recv 拼上再解析
 * - Malformed：格式不对（请求行少字段、版本不是 RTSP/、头部分超过 8 KB 还没结束），应该回 400 并断开
 */
enum class RequestParseResult { Complete, NeedMoreData, Malformed };

/**
 * @brief 从已经收到的文本开头解析一个完整的 RTSP 请求
 * @param[in]  receivedText   这条连接上已经收到、还没处理的全部文本（可能不止一个请求，也可能不到一个）
 * @param[out] outputRequest  返回 Complete 时填好的请求；其他返回值时不改
 * @param[out] consumedBytes  返回 Complete 时这个请求占了 receivedText 开头的多少字节（头 + 空行 + 正文），
 *                            调用方据此把它从缓冲区里删掉；其他返回值时不改
 * @return Complete / NeedMoreData / Malformed，含义见 RequestParseResult
 * @note 只解析开头的一个请求；缓冲区里还有剩余时，调用方删掉 consumedBytes 后再调一次
 */
RequestParseResult parseRtspRequest(const std::string &receivedText, RtspRequest &outputRequest, size_t &consumedBytes);

/**
 * @brief 枚举 → 方法名字符串，打日志用
 * @param[in] method 方法枚举
 * @return "OPTIONS" / "DESCRIBE" / "SETUP" / "PLAY" / "TEARDOWN"；Unknown 返回 "UNKNOWN"
 * @note 返回的是字符串常量，不用释放
 */
const char *getRtspMethodName(RtspMethod method);
