#pragma once

#include <string>

// M3b：H.264 文件 → PS 文件（不节流、不循环）。返回 0 = 成功
int runM3WritePsFile(const std::string &inputPath, const std::string &outputPath);
