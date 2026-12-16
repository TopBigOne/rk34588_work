#include "app/m2_h264_file_stream.h"

#include "app/m3_single_client_stream.h"

// 说明见 m2_h264_file_stream.h
int runM2H264FileStream(const char *filePath) {
    // M3 起“读文件 → 切 NAL → 分帧 → 找参数集”挪进了 FileAccessUnitSource（source/file_access_unit_source），
    // 监听和 accept 循环挪进了 m3 的 serveClientsOneAtATime。m2 = 文件源、播完不循环。
    // 留着 m2 入口是为了 M3 验收第 5 条：用同一套代码重测 M2，结果要和 M2 时一样
    return runSingleClientFileStream(filePath, false);
}
