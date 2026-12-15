//
// Created by DEV on 2026/12/15.
//

#pragma once
#include <string>
#include <utility>
#include <vector>
std::string buildRtspResponse(int statusCode, const char *reasonPhrase, int cseq,
                              const std::vector<std::pair<std::string, std::string>> &extraHeaders,
                              const std::string &body);
