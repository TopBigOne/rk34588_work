#pragma once

#include <string>

// M1：H.264 裸流文件 → FLV 文件（不节流，写完就退出）
int runM1WriteFlvFile(const std::string &inputFilePath, const std::string &outputFilePath, int frameCount);
