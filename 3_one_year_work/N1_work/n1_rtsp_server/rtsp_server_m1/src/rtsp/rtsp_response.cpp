//
// Created by DEV on 2026/12/15.
//

#include "rtsp_response.h"


std::string buildRtspResponse(int statusCode, const char *reasonPhrase, int cseq,
                              const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                              const std::string &body) {
    std::string responseText = "RTSP/1.0 " + std::to_string(statusCode) + " " + reasonPhrase + "\r\n";
    if (cseq >= 0) {
        responseText += "CSeq: " + std::to_string(cseq) + "\r\n";
    }
    responseText += "Server: n1_rtsp_server\r\n";
    for (const auto &[headerName, headerValue]: extraHeaders) {
        responseText += headerName + ": " + headerValue + "\r\n";
    }
    if (!body.empty()) {
        responseText += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    }
    responseText += "\r\n"; // 空行：头部分结束
    responseText += body;
    return responseText;
}
