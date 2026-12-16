//
// Created by DEV on 2026/12/15.
//
// RTSP 回复的拼装（RFC 2326 第 7 节“Response”）。
//
// 回复也是纯文本，格式和 HTTP 回复一样：
//
//   RTSP/1.0 200 OK\r\n                  ← 状态行：版本 空格 状态码 空格 原因短语
//   CSeq: 3\r\n                          ← 必须原样带回请求里的 CSeq
//   Server: n1_rtsp_server\r\n
//   Session: 578970E3;timeout=60\r\n     ← 其他头由调用方给（extraHeaders）
//   Content-Length: 274\r\n              ← 有正文才有，正文字节数
//   \r\n                                 ← 空行：头部分结束
//   v=0 ...                              ← 正文（DESCRIBE 回的 SDP）
//
#pragma once
#include <string>
#include <utility>
#include <vector>

/**
 * @brief 拼出一个完整的 RTSP 回复文本（状态行 + 头 + 空行 + 正文）
 * @param[in] statusCode   状态码（RFC 2326 第 7.1.1 节），本工程用到的：
 *                         200 OK；400 Bad Request（请求格式不对）；454 Session Not Found（Session 头对不上）；
 *                         455 Method Not Valid in This State（例如没 SETUP 就 PLAY）；
 *                         461 Unsupported Transport（Transport 不是 RTP/AVP/TCP）；501 Not Implemented（不支持的方法）
 * @param[in] reasonPhrase 原因短语，给人看的，例如 "OK"；客户端只看状态码
 * @param[in] cseq         请求里的 CSeq，原样带回；< 0 表示请求里没有（或解析失败），回复里就不写 CSeq 头
 * @param[in] extraHeaders 额外的头，按顺序写出，每项是（名字，值），例如 {"Session", "578970E3"}
 * @param[in] body         正文；非空时自动加 Content-Length 头（单位字节）
 * @return 完整的回复文本，直接 send 出去即可
 * @note Server 头每次都带，值写死 n1_rtsp_server，只是告诉对方是谁回的
 */
std::string buildRtspResponse(int statusCode, const char *reasonPhrase, int cseq,
                              const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                              const std::string &body);
