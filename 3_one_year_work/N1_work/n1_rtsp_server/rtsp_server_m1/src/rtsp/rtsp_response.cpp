//
// Created by DEV on 2026/12/15.
//

#include "rtsp_response.h"


// 参数和返回值的说明见 rtsp_response.h
std::string buildRtspResponse(int statusCode, const char *reasonPhrase, int cseq,
                              const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                              const std::string &body) {
    // 第 1 步 状态行：版本 空格 状态码 空格 原因短语
    std::string responseText = "RTSP/1.0 " + std::to_string(statusCode) + " " + reasonPhrase + "\r\n";
    // 第 2 步 CSeq：客户端靠它把回复和自己发的请求对上（RFC 2326 第 12.17 节），所以必须原样带回
    if (cseq >= 0) {
        responseText += "CSeq: " + std::to_string(cseq) + "\r\n";
    }
    responseText += "Server: n1_rtsp_server\r\n";
    // 第 3 步 调用方给的其他头（Public、Content-Type、Transport、Session、RTP-Info……）
    for (const auto &[headerName, headerValue]: extraHeaders) {
        responseText += headerName + ": " + headerValue + "\r\n";
    }
    // 第 4 步 有正文时告诉对方正文多长：对方靠 Content-Length 知道读多少字节才算读完这个回复
    if (!body.empty()) {
        responseText += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    }
    responseText += "\r\n"; // 空行：头部分结束
    responseText += body;
    return responseText;
}
