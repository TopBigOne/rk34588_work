//
// Created by DEV on 2026/12/15.
//
#pragma once
#include <cstddef>
#include <map>
#include <string>
/**
 * RTSP 支持的方法
 */
enum class RtspMethod { Options, Describe, Setup, Play, Teardown, Unknown };


struct RtspRequest {
    RtspMethod method = RtspMethod::Unknown;
    std::string methodText;
    std::string url;
    std::string version;
    int cseq = -1;
    std::map<std::string, std::string> headers;
    std::string body;
    std::string findHeader(const std::string &lowerCaseName) const;
};

/**
 * 解析结果，一次recv 不一定收到完整的请求
 */
enum class RequestParseResult { Complete, NeedMoreData, Malformed };

/**
 * 从已经收到的文本开头解析一个完成的请求
 * @param receivedText
 * @param outputRequest
 * @param consumedBytes
 * @return
 */
RequestParseResult parseRtspRequest(const std::string &receivedText, RtspRequest &outputRequest, size_t &consumedBytes);

const char *getRtspMethodName(RtspMethod method);
