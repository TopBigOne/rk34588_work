#pragma once

#include <string>
#include <utility>
#include <vector>

/**
 * @brief 拼一个 RTSP 回复的完整文本
 * @param[in] statusCode   状态码，例如 200、404、461
 * @param[in] reasonPhrase 状态说明，例如 "OK"、"Not Found"
 * @param[in] cseq         请求里的 CSeq，原样回去；< 0（请求没带 CSeq）时不写 CSeq 头
 * @param[in] extraHeaders 其他头（名字, 值），按顺序写
 * @param[in] body         正文（DESCRIBE 的 SDP）；非空时自动加 Content-Length
 * @return 例如 "RTSP/1.0 200 OK\r\nCSeq: 2\r\n...\r\n\r\n正文"
 * @note 客户端靠 CSeq 把回复和自己发的请求对上，漏了 CSeq，ffplay 会认为回复不对
 */
std::string buildRtspResponse(int statusCode, const char *reasonPhrase, int cseq,
                              const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                              const std::string &body);
